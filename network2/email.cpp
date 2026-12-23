/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2016-2022, WWIV Software Services             */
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
/**************************************************************************/
#include "network2/email.h"

// WWIV5 Network2
#include "core/log.h"
#include "core/os.h"
#include "core/scope_exit.h"
#include "core/stl.h"
#include "core/strings.h"
#include "network2/context.h"
#include "net_core/net_cmdline.h"
#include "sdk/filenames.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "sdk/usermanager.h"
#include <algorithm>
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/msgapi/message_api_wwiv.h"
#include "sdk/net/packets.h"

#include <memory>
#include <set>
#include <string>

using namespace wwiv::core;
using namespace wwiv::net;
using namespace wwiv::os;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;
using namespace wwiv::strings;

namespace wwiv::net::network2 {

// Gets the user number or 0 if it is not found.
static int GetUserNumber(const std::string& name, UserManager& um) {
  const auto max = um.num_user_records();
  auto realname_pos = 0;
  for (auto i = 0; i <= max; i++) {
    auto u = um.readuser(i);
    if (!u) {
      continue;
    }
    if (iequals(name, u->name())) {
      return i;
    }
    if (const auto matches_realname = iequals(name, u->real_name());
        matches_realname && realname_pos == 0) {
      realname_pos = i;
    } else if (matches_realname && realname_pos != 0) {
      LOG(WARNING) << "Duplicate real names";
    }
  }
  // If we didn't find a handle, use the first known position
  // of the real name.  These are not guaranteed to be unique
  // like the handles are.
  return realname_pos;
}

// Returns the sender name from the first line of an email body, which has the
// form SENDER_NAME<cr/lf>DATE_STRING<cr/lf>MESSAGE_TEXT.  Color codes, any
// remaining pipe characters, control characters, and surrounding whitespace are
// removed.
static std::string EmailSenderName(const std::string& text) {
  auto line = text.substr(0, text.find_first_of("\r\n"));
  line = stripcolors(line);
  line.erase(std::remove_if(line.begin(), line.end(),
                            [](unsigned char c) { return c < 0x20 || c == 0x7f || c == '|'; }),
             line.end());
  return StringTrim(line);
}

// The short message telling a user that network email arrived.  shortmsgrec::message
// holds 80 characters, so a long sender name is shortened to fit.
static std::string EmailNotificationText(const std::string& text) {
  static constexpr std::size_t kMaxLength = 80;
  const std::string suffix = " sent you email.";
  auto sender = EmailSenderName(text);
  if (sender.empty()) {
    return "You just received email.";
  }
  if (sender.size() + suffix.size() > kMaxLength) {
    sender.resize(kMaxLength - suffix.size());
    sender = StringTrimEnd(sender);
  }
  return StrCat(sender, suffix);
}

// Sends the notification as a live inter-instance message to each instance where
// the user is online.  Returns true if at least one instance received it.
static bool NotifyOnlineInstances(const Config& config, int user_number,
                                  const std::string& notification) {
  auto sent = false;
  Instances instances(config);
  for (const auto& inst : instances.all()) {
    if (inst.node_number() < 1 || !inst.online() || inst.user_number() != user_number) {
      continue;
    }
    // Type user is displayed as "[SYSTEM ANNOUNCEMENT]", without a local sender name.
    if (send_instance_string(config, instance_message_type_t::user, inst.node_number(), 0, 0,
                             notification)) {
      sent = true;
    }
  }
  return sent;
}

bool handle_email_byname(Context& context, NetPacket& p) {
  auto iter = std::begin(p.text());
  const auto to_name = get_message_field(p.text(), iter, {'\0'}, 80);
  VLOG(1) << "Processing email by name to: '" << to_name << "'";

  // Rest of the message is the text.
  const auto text = std::string(iter, std::end(p.text()));

  const auto user_number = GetUserNumber(to_name, context.user_manager);
  if (user_number == 0) {
    // Not found.
    LOG(ERROR) << "    ! ERROR Received email to user: '" << to_name << "' who is not found on this system; writing to dead.net";
    // Write it to DEAD_NET
    return write_deadnet_packet(context.net.dir, p);
  }
  
  p.set_text(text);
  return handle_email(context, static_cast<uint16_t>(user_number), p);
}


bool handle_email(Context& context,
  uint16_t to_user, NetPacket& p) {
  LOG(INFO) << "==============================================================";
  auto at_exit = finally(
      [] {
    LOG(INFO) << "==============================================================";
  });
  LOG(INFO) << "Processing email to user #" << to_user;

  {
    User user;
    if (!context.user_manager.readuser(&user, to_user)) {
      // Unable to read user.
      LOG(INFO) << "ERROR: Unable to read user #" << to_user << ". Discarding message.";
      return false;
    }

    if (user.deleted()) {
      LOG(INFO) << "User #" << to_user << " is deleted. Discarding message.";
      return false;
    }
  }

  EmailData d{};
  d.daten = p.nh.daten;
  d.from_network_number = context.network_number;
  d.from_system = p.nh.fromsys;
  d.from_user = p.nh.fromuser;
  // All local email should have the system number set to 0.
  d.system_number = 0;
  d.user_number = to_user;

  auto iter = std::begin(p.text());
  d.title = get_message_field(p.text(), iter, {'\0', '\r', '\n'}, 80);
  // Rest of the message is the text of the form:
  // SENDER_NAME<cr/lf>DATE_STRING<cr/lf>MESSAGE_TEXT.
  d.text = std::string(iter, std::end(p.text()));
  LOG(INFO) << "  Title: '" << d.title << "'";

  auto email = context.email_api().OpenEmail();
  if (!email) {
    LOG(ERROR) << "    ! ERROR creating email class; writing to dead.net";
    return write_deadnet_packet(context.net.dir, p);
  }
  if (const auto added = email->AddMessage(d); !added) {
    LOG(ERROR) << "    ! ERROR adding email message; writing to dead.net";
    return write_deadnet_packet(context.net.dir, p);
  }
  User user;
  context.user_manager.readuser(&user, d.user_number);
  auto num_waiting = user.email_waiting();
  num_waiting++;
  user.email_waiting(num_waiting);
  context.user_manager.writeuser(&user, d.user_number);
  // Tell the recipient.  If the user is online, a live inter-instance message
  // is shown within a few seconds.  Otherwise, or if no online instance could
  // be sent one, a short message is left to be shown at the next logon.  This
  // runs after the email_waiting update, since send_local reads and writes the
  // user record to set the short message waiting flag.
  const auto notification = EmailNotificationText(d.text);
  if (!NotifyOnlineInstances(context.config, d.user_number, notification)) {
    if (!context.ssm.send_local(d.user_number, notification)) {
      LOG(WARNING) << "    ! Unable to send short message to user #" << d.user_number;
    }
  }
  LOG(INFO) << "    + Received Email  '" << d.title << "'";
  return true;
}

}
