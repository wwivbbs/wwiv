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
#include "bbs/multmail.h"

#include "bbs/bbs.h"
#include "bbs/bbsutl.h"
#include "bbs/email.h"
#include "bbs/finduser.h"
#include "bbs/inmsg.h"
#include "bbs/sysoplog.h"
#include "common/com.h"
#include "common/input.h"
#include "common/output.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/findfiles.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "fmt/format.h"
#include "local_io/keycodes.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/names.h"
#include "sdk/status.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

namespace {

constexpr int MAX_LIST = 40;

bool mailbox_full(const Config& config, const User& user) {
  const auto max_waiting = config.max_waiting() * (user.sl() == 255 ? 5 : 1);
  return user.email_waiting() > max_waiting || user.email_waiting() > 200;
}

// The users in the list who can still get mail. Says so if any can't.
std::vector<uint16_t> check_recipients(const std::vector<int>& list) {
  std::vector<uint16_t> result;
  for (const auto user_number : list) {
    User user;
    a()->users()->readuser(&user, user_number);
    if (mailbox_full(*a()->config(), user)) {
      bout.print("{} mailbox full, not sent.\r\n", a()->names()->UserName(user_number));
    } else if (user.deleted()) {
      bout.outstr("User deleted, not sent.\r\n");
    } else {
      result.push_back(static_cast<uint16_t>(user_number));
    }
  }
  return result;
}

// Adds the lines that end each multi-mail to its text.
std::string add_footer(std::string text, const std::vector<uint16_t>& recipients, bool show_all) {
  while (text.ends_with(wwiv::local::io::CZ)) {
    text.pop_back();
  }
  text += "\003"
          "7----\r\n";
  if (show_all) {
    std::string line = "\003"
                       "6CC: \003"
                       "1";
    for (auto i = 0; i < ssize(recipients); i++) {
      if (i > 0 && i % 3 == 0) {
        text += line + "\r\n";
        line = "\003"
               "1    ";
      }
      line += fmt::format("{:<22.22}  ", a()->names()->UserName(recipients[i]));
    }
    text += line + "\r\n";
  }
  text += "\003"
          "7----\r\n";
  text += fmt::format("\003"
                      "2Mail Sent to {} Addresses!\r\n",
                      recipients.size());
  return text;
}

void send_multimail(const std::vector<int>& list) {
  bout.nl();
  MessageEditorData data(a()->user()->name_and_number());
  data.need_title = true;
  if (a()->config()->sl(a()->sess().effective_sl()).ability & ability_email_anony) {
    data.anonymous_flag = anony_enable_anony;
  }
  bout.outstr("|#5Show all recipients in mail? ");
  const auto show_all = bin.yesno();

  a()->sess().irt("Multi-Mail");
  File::Remove(QUOTES_TXT);
  data.aux = "email";
  data.fsed_flags = FsedFlags::FSED;
  data.to_name = "Multi-Mail";
  data.msged_flags = MSGED_FLAG_NONE;
  if (!inmsg(data)) {
    return;
  }

  const auto recipients = check_recipients(list);
  if (recipients.empty()) {
    return;
  }

  msgapi::EmailData email;
  email.title = data.title;
  email.text = add_footer(data.text, recipients, show_all);
  email.anony = static_cast<uint8_t>(data.anonymous_flag);
  email.from_user = static_cast<uint16_t>(a()->sess().user_num());
  email.daten = daten_t_now();
  std::vector<uint16_t> sent;
  if (auto api = OpenEmailApi()) {
    sent = api->AddMultiMail(email, recipients);
  }
  // It changed the number of mails sent today.
  a()->status_manager()->reload_status();
  if (sent.empty()) {
    bout.outstr("\r\n|#6Unable to save the message.\r\n");
    return;
  }

  bout.outstr("Mail sent to:\r\n");
  sysoplog("Multi-Mail to:");
  for (const auto user_number : sent) {
    if (user_number == 1) {
      a()->user()->feedback_today(a()->user()->feedback_today() + 1);
      a()->user()->feedback_sent(a()->user()->feedback_sent() + 1);
    } else {
      a()->user()->email_today(a()->user()->email_today() + 1);
      a()->user()->email_sent(a()->user()->email_sent() + 1);
    }
    const auto line = StrCat("  ", a()->names()->UserName(user_number));
    sysoplog(line);
    bout.outstr(line);
    bout.nl();
  }
  for (const auto user_number : recipients) {
    if (!contains(sent, user_number)) {
      bout.print("|#6Unable to send to {}.\r\n", a()->names()->UserName(user_number));
    }
  }
}

// Returns the user that mail to name goes to, or 0 after saying why there's none.
int find_recipient(const std::string& name) {
  uint16_t system_number = 0;
  auto user_number = static_cast<uint16_t>(std::max(0, finduser1(name)));
  if (user_number != 0 && ForwardMessage(&user_number, &system_number)) {
    bout.outstr("\r\nForwarded.\r\n\n");
    if (system_number) {
      bout.outstr("Forwarded to another system.\r\n");
      bout.outstr("Can't send multi-mail to another system.\r\n\n");
      return 0;
    }
  }
  if (user_number == 0) {
    bout.outstr("\r\nUnknown user.\r\n\n");
    return 0;
  }
  User user;
  a()->users()->readuser(&user, user_number);
  if (mailbox_full(*a()->config(), user)) {
    bout.outstr("\r\nMailbox full.\r\n\n");
    return 0;
  }
  if (user.deleted()) {
    bout.outstr("\r\nDeleted user.\r\n\n");
    return 0;
  }
  bout.print("     -> {}\r\n", a()->names()->UserName(user_number));
  return user_number;
}

// Adds the user with this name to the list. Returns false once the list is full.
bool add_name(std::vector<int>& list, const std::string& name, bool allow_duplicates) {
  if (const auto user_number = find_recipient(name); user_number != 0) {
    if (!allow_duplicates && contains(list, user_number)) {
      bout.outstr("\r\nAlready in list, not added.\r\n\n");
    } else {
      list.push_back(user_number);
    }
  }
  return size_int(list) < MAX_LIST;
}

void add_typed_names(std::vector<int>& list) {
  bout.nl();
  bout.print("Enter names/numbers for users, one per line, max {}.\r\n\n", MAX_LIST);
  auto more = size_int(list) < MAX_LIST;
  while (more && !a()->sess().hangup()) {
    bout.outstr("|#2>");
    const auto name = bin.input(40);
    if (name.empty()) {
      return;
    }
    more = add_name(list, name, false);
  }
  if (!more) {
    bout.outstr("\r\nList full.\r\n\n");
  }
}

void add_mailing_list(std::vector<int>& list) {
  FindFiles ff(FilePath(a()->config()->datadir(), "*.mml"), FindFiles::FindFilesType::files,
               FindFiles::WinNameType::long_name);
  if (ff.empty()) {
    bout.outstr("\r\nNo mailing lists available.\r\n\n");
    return;
  }
  bout.outstr("\r\nAvailable mailing lists:\r\n\n");
  auto max_length = 8;
  for (const auto& f : ff) {
    const auto name = std::filesystem::path(f.name).stem().string();
    max_length = std::max(max_length, size_int(name));
    bout.outstr(name);
    bout.nl();
  }
  bout.outstr("\r\n|#2Which? ");
  const auto name = bin.input(max_length);
  // The name is in upper case, but the filename may not be.
  const auto it = std::find_if(ff.begin(), ff.end(), [&](const auto& f) {
    return iequals(std::filesystem::path(f.name).stem().string(), name);
  });
  if (it == ff.end()) {
    bout.outstr("\r\nUnknown mailing list.\r\n\n");
    return;
  }
  TextFile file(FilePath(a()->config()->datadir(), it->name), "rt");
  if (!file.IsOpen()) {
    bout.outstr("\r\nUnknown mailing list.\r\n\n");
    return;
  }
  auto more = size_int(list) < MAX_LIST;
  for (const auto& line : file.ReadFileIntoVector()) {
    const auto user_name = ToStringUpperCase(StringTrim(line));
    if (!more || a()->sess().hangup()) {
      break;
    }
    if (!user_name.empty()) {
      more = add_name(list, user_name, so());
    }
  }
  if (!more) {
    bout.outstr("\r\nList full.\r\n\n");
  }
}

void show_list(const std::vector<int>& list) {
  bout.nl();
  for (auto i = 0; i < ssize(list); i++) {
    bout.print("{}. {}\r\n", i + 1, a()->names()->UserName(list[i]));
  }
}

void delete_from_list(std::vector<int>& list) {
  if (list.empty()) {
    return;
  }
  show_list(list);
  bout.outstr("\r\n|#2Delete which? ");
  if (const auto n = to_number<int>(bin.input(2)); n > 0 && n <= ssize(list)) {
    list.erase(list.begin() + n - 1);
  }
}

} // namespace

void slash_e() {
  if (File::freespace_for_path(a()->config()->msgsdir()) < 10) {
    bout.outstr("\r\nSorry, not enough disk space left.\r\n\n");
    return;
  }
  if ((a()->user()->feedback_today() >= 10 ||
       a()->user()->email_today() >= a()->config()->sl(a()->sess().effective_sl()).emails) &&
      !cs()) {
    bout.outstr("Too much mail sent today.\r\n\n");
    return;
  }
  if (a()->user()->restrict_email()) {
    bout.outstr("You can't send mail.\r\n");
    return;
  }
  std::vector<int> list;
  auto done = false;
  do {
    bout.nl(2);
    bout.print("|#2Multi-Mail: List: {} : A,M,D,L,E,Q,? : ", list.size());
    switch (onek("QAMDEL?")) {
    case '?':
      bout.printfile(MMAIL_NOEXT);
      break;
    case 'Q':
      done = true;
      break;
    case 'A':
      add_typed_names(list);
      break;
    case 'M':
      add_mailing_list(list);
      break;
    case 'E':
      if (list.empty()) {
        bout.outstr("\r\nNeed to specify some users first - use A or M\r\n\n");
      } else {
        send_multimail(list);
        done = true;
      }
      break;
    case 'D':
      delete_from_list(list);
      break;
    case 'L':
      show_list(list);
      break;
    }
    a()->CheckForHangup();
  } while (!done && !a()->sess().hangup());
}
