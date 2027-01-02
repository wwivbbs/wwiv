/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)1998-2022, WWIV Software Services             */
/*                                                                        */
/*    Licensed  under the  Apache License, Version  2.0 (the "License");  */
/*    you may not use this  file  except in compliance with the License.  */
/*    You may obtain a copy of the License at                             */
/*                                                                        */
/*                http://www.apache.org/licenses/LICENSE-2.0              */
/*                                                                        */
/*    Unless  required  by  applicable  law  or agreed to  in  writing,   */
/*    software  distributed  under  the  License  is  distributed on an   */
/*    "AS IS"  BASIS, WITHOUT  WARRANTIES  OR  CONDITIONS OF ANY  KIND,   */
/*    either  express  or implied.  See  the  License for  the specific   */
/*    language governing permissions and limitations under the License.   */
/*                                                                        */
/**************************************************************************/
#include "bbs/subacc.h"

#include "bbs/application.h"
#include "bbs/bbs.h"
#include "bbs/connect1.h"
#include "common/context.h"
#include "common/output.h"
#include "core/log.h"
#include "core/stl.h"
#include "sdk/msgapi/message_api.h"
#include "sdk/msgapi/message_area_wwiv.h"
#include "sdk/net/packets.h"
#include "sdk/status.h"
#include "sdk/subxtr.h"
#include "sdk/vardec.h"

#include <algorithm>
#include <exception>
#include <memory>
#include <optional>

using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;

// The current sub. It opens and closes its file for each call, unless open_sub has locked it.
static std::unique_ptr<MessageArea> area;

// The post get_post read last and its number, or 0 if none has been read since the sub was
// opened by iscan1. resynch uses it to find that post again.
static postrec last_post;
static int last_post_num{0};

// Opens a sub, creating it if necessary. Returns null if it can't.
static std::unique_ptr<MessageArea> open_area(int sub_number) {
  const auto& sub = a()->subs().sub(sub_number);
  try {
    auto* api = a()->msgapi(sub.storage_type);
    if (!api->Exist(sub) && !api->Create(sub, sub_number)) {
      return nullptr;
    }
    return api->Open(sub, sub_number);
  } catch (const std::exception& e) {
    LOG(ERROR) << "Unable to open sub " << sub.filename << ": " << e.what();
    return nullptr;
  }
}

static MessageHeader to_header(const postrec& p) {
  return MessageHeader(p, "", "", "", a()->msgapi(2));
}

// Another node may have changed it.
static void update_num_messages() {
  a()->SetNumMessagesInCurrentMessageArea(area->number_of_messages());
}

void close_sub() {
  if (area) {
    area->Unlock();
  }
}

bool open_sub(bool wr) {
  close_sub();
  if (!area || !area->Lock(wr ? MessageArea::LockType::exclusive : MessageArea::LockType::shared)) {
    return false;
  }
  if (wr) {
    update_num_messages();
  }
  return true;
}

uint32_t WWIVReadLastRead(int sub_number) {
  const auto sub = open_area(sub_number);
  if (!sub) {
    return 0;
  }
  const auto h = sub->ReadMessageHeader(sub->number_of_messages());
  // Not sure why but iscan1 returned 1 for empty subs.
  return h ? h->last_read() : 1;
}

// Initializes use of a sub value (a()->subs().subs()[], not a()->usub[]).  If quick, then
// don't worry about anything detailed, just grab qscan info.
bool iscan1(int sub_index) {
  // forget it if an invalid sub #
  if (sub_index < 0 || sub_index >= size_int(a()->subs().subs())) {
    return false;
  }

  // go to correct net #
  if (!a()->subs().sub(sub_index).nets.empty()) {
    set_net_num(a()->subs().sub(sub_index).nets[0].net_num);
  } else {
    set_net_num(0);
  }

  close_sub();
  area = open_area(sub_index);
  if (!area) {
    return false;
  }

  // set sub
  a()->sess().SetCurrentReadMessageArea(sub_index);
  last_post_num = 0;
  // Callers that need the sub's last qscan use WWIVReadLastRead to get it.
  update_num_messages();
  return true;
}

// Initializes use of a sub (a()->usub[] value, not a()->subs().subs()[] value).
int iscan(int b) { return iscan1(a()->usub[b].subnum); }

// Returns info for a post.
postrec* get_post(int mn) {
  if (mn < 1 || !area) {
    return nullptr;
  }
  last_post_num = std::min(mn, a()->GetNumMessagesInCurrentMessageArea());
  // Callers don't expect null for a post that the sub should have, so give them an empty one if
  // it can't be read.
  const auto h = area->ReadMessageHeader(last_post_num);
  last_post = h ? h->data() : postrec{};
  return &last_post;
}

void write_post(int mn, postrec* pp) {
  if (area && !area->WriteMessageHeader(mn, to_header(*pp))) {
    LOG(ERROR) << "Unable to change post #" << mn << " in " << a()->current_sub().filename;
  }
}

void add_post(postrec* pp) {
  if (!area) {
    return;
  }
  // get updated info
  a()->status_manager()->reload_status();
  // The callers save the text and send the post to the network themselves, so they can't use
  // AddMessage yet.
  auto* wwiv_area = dynamic_cast<WWIVMessageArea*>(area.get());
  if (!wwiv_area || !wwiv_area->AddPost(*pp)) {
    LOG(ERROR) << "Unable to add a post to " << a()->current_sub().filename;
  }
  update_num_messages();
}

bool add_message(Message& message, const MessageAreaOptions& options) {
  if (!area) {
    return false;
  }
  if (options.send_post_to_network && options.truncate_network_post &&
      area->has_network_post_limit()) {
    if (const auto length = area->network_post_length(message, options);
        length > kMaxNetworkPostLength) {
      bout.print("Message truncated by {} bytes for the network.\r\n",
                 length - kMaxNetworkPostLength);
    }
  }
  const auto added = area->AddMessage(message, options);
  update_num_messages();
  return added;
}

void delete_message(int mn) {
  if (!area) {
    return;
  }
  // see if anything changed
  a()->status_manager()->reload_status();
  if (!area->DeleteMessage(mn)) {
    LOG(ERROR) << "Unable to delete post #" << mn << " from " << a()->current_sub().filename;
    return;
  }
  update_num_messages();
  // The last post read may be gone or have a new number, so resynch can't look for it.
  last_post_num = 0;

  // Tell the other nodes that the posts changed.
  a()->status_manager()->Run([](Status& s) { s.increment_filechanged(Status::file_change_posts); });
}

bool resynch(int* msgnum, const postrec* pp) {
  if (!area) {
    return false;
  }
  std::optional<postrec> post;
  if (pp) {
    post = *pp;
  } else if (*msgnum == last_post_num) {
    post = last_post;
  }

  a()->status_manager()->reload_status();
  update_num_messages();

  const auto num_messages = a()->GetNumMessagesInCurrentMessageArea();
  const auto in_range = *msgnum <= num_messages;
  *msgnum = std::min(*msgnum, num_messages);
  if (num_messages < 1) {
    // The last post read is gone, so don't look for it once there are new posts.
    last_post_num = 0;
  }
  if (*msgnum < 1) {
    return false;
  }
  if (!post) {
    // The post at msgnum hasn't been read, so there's nothing to look for.
    return in_range;
  }
  const auto found = area->ResyncMessage(*msgnum, to_header(*post));
  // Callers go on from here, so it's the post that the next resynch looks for.
  if (!get_post(*msgnum)) {
    last_post_num = 0;
  }
  return found;
}

bool delete_post(int* msgnum, const postrec& p) {
  if (!open_sub(true)) {
    return false;
  }
  const auto found = resynch(msgnum, &p);
  if (found) {
    delete_message(*msgnum);
  }
  close_sub();
  return found;
}
