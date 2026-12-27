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
#include "bbs/message_file.h"
#include "common/context.h"
#include "core/file.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/msgapi/sub_file.h"
#include "sdk/status.h"
#include "sdk/subxtr.h"
#include "sdk/vardec.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::stl;
using namespace wwiv::strings;

// The current sub: its file while it's open, and its path.
static std::unique_ptr<SubFile> sub_file;
static std::filesystem::path sub_path;

// The post get_post read last and its number, or 0 if none has been read since the sub was
// opened by iscan1. resynch uses it to find that post again.
static postrec last_post;
static int last_post_num{0};

static std::filesystem::path path_of_sub(int sub_number) {
  return FilePath(a()->config()->datadir(), StrCat(a()->subs().sub(sub_number).filename, ".sub"));
}

void close_sub() { sub_file.reset(); }

bool open_sub(bool wr) {
  // Close it first, so that it isn't open twice.
  sub_file.reset();
  auto f =
      std::make_unique<SubFile>(sub_path, wr ? SubFile::Access::create : SubFile::Access::read);
  if (!f->IsOpen()) {
    return false;
  }
  sub_file = std::move(f);
  if (wr) {
    // Another node may have changed it.
    a()->SetNumMessagesInCurrentMessageArea(sub_file->number_of_posts());
  }
  return true;
}

// Opens the current sub unless it's already open, and then closes it again when done.
class NeedSub {
public:
  explicit NeedSub(bool wr) : close_(!sub_file) {
    if (close_) {
      open_sub(wr);
    }
  }
  ~NeedSub() {
    if (close_) {
      close_sub();
    }
  }
  explicit operator bool() const { return sub_file != nullptr; }

private:
  const bool close_;
};

uint32_t WWIVReadLastRead(int sub_number) {
  const auto path = path_of_sub(sub_number);
  // Create it if necessary.
  SubFile f(path, File::Exists(path) ? SubFile::Access::read : SubFile::Access::create);
  if (!f.IsOpen()) {
    return 0;
  }
  const auto p = f.read(f.number_of_posts());
  // Not sure why but iscan1 returned 1 for empty subs.
  return p ? p->qscan : 1;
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

  sub_path = path_of_sub(sub_index);
  // Create it if necessary.
  if (!open_sub(!File::Exists(sub_path))) {
    return false;
  }

  // set sub
  a()->sess().SetCurrentReadMessageArea(sub_index);
  last_post_num = 0;
  a()->SetNumMessagesInCurrentMessageArea(sub_file->number_of_posts());

  // Callers that need the sub's last qscan use WWIVReadLastRead to get it.
  close_sub();
  return true;
}

// Initializes use of a sub (a()->usub[] value, not a()->subs().subs()[] value).
int iscan(int b) { return iscan1(a()->usub[b].subnum); }

// Returns info for a post.
postrec* get_post(int mn) {
  if (mn < 1) {
    return nullptr;
  }
  const NeedSub sub(false);
  if (!sub) {
    return nullptr;
  }
  last_post_num = std::min(mn, a()->GetNumMessagesInCurrentMessageArea());
  // Callers don't expect null for a post that the sub should have, so give them an empty one if
  // it can't be read.
  last_post = sub_file->read(last_post_num).value_or(postrec{});
  return &last_post;
}

void write_post(int mn, postrec* pp) {
  if (sub_file) {
    sub_file->write(mn, *pp);
  }
}

void add_post(postrec* pp) {
  const NeedSub sub(true);
  if (!sub) {
    return;
  }
  // get updated info
  a()->status_manager()->reload_status();
  if (!sub_file->add(*pp)) {
    LOG(ERROR) << "Unable to add a post to " << sub_path;
  }
  a()->SetNumMessagesInCurrentMessageArea(sub_file->number_of_posts());
}

void delete_message(int mn) {
  const NeedSub sub(true);
  // see if anything changed
  a()->status_manager()->reload_status();
  if (!sub || mn < 1 || mn > a()->GetNumMessagesInCurrentMessageArea()) {
    return;
  }
  const auto post = sub_file->read(mn);
  if (!post) {
    return;
  }
  remove_link(&post->msg, a()->current_sub().filename);
  if (!sub_file->remove(mn)) {
    LOG(ERROR) << "Unable to delete post #" << mn << " from " << sub_path;
  }
  a()->SetNumMessagesInCurrentMessageArea(sub_file->number_of_posts());
  // The last post read may be gone or have a new number, so resynch can't look for it.
  last_post_num = 0;

  // Record that the posts changed, even if this one had no text for remove_link to free.
  a()->status_manager()->Run([](Status& s) { s.increment_filechanged(Status::file_change_posts); });
}

bool resynch(int* msgnum, const postrec* pp) {
  std::optional<postrec> post;
  if (pp) {
    post = *pp;
  } else if (*msgnum == last_post_num) {
    post = last_post;
  }

  a()->status_manager()->reload_status();
  const NeedSub sub(false);
  if (sub) {
    // Another node may have changed it.
    a()->SetNumMessagesInCurrentMessageArea(sub_file->number_of_posts());
  }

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
  if (!sub) {
    return false;
  }
  const auto found = sub_file->find(*msgnum, *post);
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
