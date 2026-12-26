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
#include "bbs/attach.h"

#include "bbs/bbs.h"
#include "bbs/bbsutl.h"
#include "bbs/email.h"
#include "bbs/read_message.h"
#include "bbs/sr.h"
#include "bbs/sysoplog.h"
#include "bbs/utility.h"
#include "bbs/xfer.h"
#include "common/com.h"
#include "common/input.h"
#include "common/output.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "local_io/wconstants.h"
#include "sdk/config.h"
#include "sdk/msgapi/email_attachments.h"
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/names.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::strings;

namespace {

struct SentMail {
  // Where it is in email.dat.
  int number{0};
  mailrec m{};
};

EmailAttachments attachments() { return EmailAttachments(a()->config()->datadir()); }

std::filesystem::path attachment_path(const std::string& filename) {
  return FilePath(a()->GetAttachmentDirectory(), filename);
}

// The mail that the user sent, newest first. The mail file isn't left open, because that keeps
// the other nodes from using it.
std::vector<SentMail> read_sent_mail() {
  std::vector<SentMail> result;
  const auto email = OpenEmailApi();
  if (!email) {
    return result;
  }
  for (auto i = email->number_of_email_records() - 1; i >= 0; i--) {
    SentMail mail{i};
    if (email->read_email_header(i, mail.m) && mail.m.fromsys == 0 &&
        mail.m.fromuser == a()->sess().user_num() && mail.m.touser != 0) {
      result.push_back(mail);
    }
  }
  return result;
}

bool set_has_attachment(SentMail& mail, bool attached) {
  const auto email = OpenEmailApi();
  return email && email->set_has_attachment(mail.number, mail.m, attached);
}

std::string recipient(const mailrec& m) {
  if (m.tosys != 0) {
    return fmt::format("User {} System {}", m.touser, m.tosys);
  }
  return a()->names()->UserName(m.touser);
}

void show_header(const mailrec& m) {
  const auto hidden =
      m.tosys == 0 && (m.anony & (anony_receiver | anony_receiver_pp | anony_receiver_da)) != 0 &&
      (a()->config()->sl(a()->sess().effective_sl()).ability & ability_read_email_anony) == 0;
  bout.nl();
  bout.print("|#1  To|#7: |#2{}\r\n", hidden ? ">UNKNOWN<" : recipient(m));
  bout.print("|#1Subj|#7: |#2{}\r\n", m.title);
  // Signed, because the clock may have been set back since.
  const auto days_ago =
      (static_cast<int64_t>(daten_t_now()) - static_cast<int64_t>(m.daten)) / SECONDS_PER_DAY;
  bout.print("|#1Sent|#7: |#2 {} days ago\r\n", days_ago);
  if (m.status & status_file) {
    if (const auto fsr = attachments().find(m.daten)) {
      bout.print("|#1Filename|#0.... |#2{} ({} bytes)|#0\r\n", fsr->filename, fsr->numbytes);
    } else {
      bout.outstr("|#1Filename|#0.... |#2Unknown or missing|#0\r\n");
    }
  }
  bout.nl();
}

// Reads the text while the mail file is open, so other nodes can't delete the mail. If it was
// deleted since it was listed, its text may have been replaced by someone else's mail.
std::optional<Type2MessageData> read_text(SentMail& mail) {
  const auto email = OpenEmailApi();
  if (!email) {
    bout.outstr("Unable to open the mail file.\r\n");
    return std::nullopt;
  }
  if (!email->reread_email_header(mail.number, mail.m)) {
    bout.outstr("That mail has been deleted.\r\n");
    return std::nullopt;
  }
  return read_type2_message(&mail.m.msg, mail.m.anony & 0x0f, false, "email", 0, 0);
}

void read_mail(SentMail& mail) {
  bout.nl(2);
  auto msg = read_text(mail);
  if (!msg) {
    return;
  }
  const auto& m = mail.m;
  msg->title = m.title;
  auto fake_msgno = -1;
  auto next = false;
  display_type2_message(fake_msgno, *msg, &next);
  if (m.status & status_file) {
    if (const auto fsr = attachments().find(m.daten)) {
      bout.print("Attached file: {} ({} bytes).\r\n", fsr->filename, fsr->numbytes);
    } else {
      bout.outstr("File attached but attachment data missing.  Alert sysop!\r\n");
    }
  }
}

bool remove_attachment(SentMail& mail) {
  if (!set_has_attachment(mail, false)) {
    bout.outstr("Mail file changed; try again.\r\n");
    return false;
  }
  if (const auto fsr = attachments().Remove(mail.m.daten)) {
    File::Remove(attachment_path(fsr->filename));
  }
  bout.outstr("File attachment removed.\r\n");
  return true;
}

// The name has to fit in the record too.
bool is_valid_filename(const std::string& name) {
  return okfn(name) && name.find_first_of("*?") == std::string::npos &&
         name.size() < sizeof(filestatusrec::filename);
}

// Asks a sysop for a file on this computer. Empty if they don't choose one.
std::string select_local_file() {
  bout.outstr("|#5Path/filename (wildcards okay) : \r\n");
  // Not input_path, which makes the path lower case and doesn't allow wildcards.
  auto path = bin.input_text(60);
  if (path.empty()) {
    return {};
  }
  bout.nl();
  if (path.find_first_of("*?") != std::string::npos) {
    path = get_wildlist(path);
    if (path.empty()) {
      return {};
    }
  }
  if (!File::Exists(path) || !is_valid_filename(stripfn(path))) {
    bout.outstr("File doesn't exist or invalid filename.\r\n");
    return {};
  }
  bout.print("\r\n|#5{}? ", path);
  return bin.yesno() ? path : "";
}

// Asks for another name while there's already a file with this one. Empty if they give up.
std::string unused_filename(std::string name) {
  if (!File::Exists(attachment_path(name))) {
    return name;
  }
  bout.outstr("Target file exists.\r\n");
  while (!a()->sess().hangup()) {
    bout.outstr("|#5New name? ");
    if (!bin.yesno()) {
      return {};
    }
    bout.outstr("|#5Filename: ");
    name = stripfn(bin.input(12, true));
    if (is_valid_filename(name) && !File::Exists(attachment_path(name))) {
      return name;
    }
    bout.outstr("Try Again.\r\n");
  }
  return {};
}

bool copy_local_file(const std::filesystem::path& from, const std::filesystem::path& to) {
  std::error_code ec;
  if (!std::filesystem::copy_file(from, to, ec)) {
    bout.outstr("\r\n|#6Error in copy.\r\n");
    bin.getkey();
    return false;
  }
  bout.outstr("done.\r\n");
  return true;
}

bool upload_file(const std::filesystem::path& to) {
  auto received = 0;
  // -1 leaves out the batch queue, which is only for file areas.
  receive_file(to, &received, "", -1);
  return received != 0;
}

// Asks for a file and puts it in the attachment directory. Returns its name there.
std::optional<std::string> get_new_file(const mailrec& m) {
  bout.nl();
  auto upload = !so();
  if (!upload && a()->sess().incom()) {
    bout.outstr("|#5Upload from remote? ");
    upload = bin.yesno();
  }
  std::string local_path;
  std::string name;
  if (upload) {
    bout.outstr("|#2Filename: ");
    name = stripfn(bin.input(12, true));
  } else {
    local_path = select_local_file();
    if (local_path.empty()) {
      return std::nullopt;
    }
    name = stripfn(local_path);
  }
  // Another mail sent in the same second may have a file.
  if (!is_valid_filename(name) || attachments().find(m.daten)) {
    bout.outstr("File already exists or invalid filename.\r\n");
    return std::nullopt;
  }
  name = unused_filename(name);
  if (name.empty()) {
    return std::nullopt;
  }
  const auto path = attachment_path(name);
  if (!(upload ? upload_file(path) : copy_local_file(local_path, path))) {
    return std::nullopt;
  }
  return name;
}

void add_attachment(SentMail& mail) {
  if (File::freespace_for_path(a()->GetAttachmentDirectory()) < 500) {
    bout.outstr("Not enough free space to attach a file.\r\n");
    return;
  }
  const auto name = get_new_file(mail.m);
  if (!name) {
    return;
  }
  const auto path = attachment_path(*name);
  std::error_code ec;
  const auto size = static_cast<uint32_t>(std::filesystem::file_size(path, ec));
  if (ec) {
    bout.outstr("\r\n\nFile not found.\r\n\n");
    return;
  }
  bout.print("|#5Attach {} ({} bytes) to Email? ", *name, size);
  if (!bin.yesno()) {
    File::Remove(path);
    return;
  }
  auto list = attachments();
  if (!list.Add(mail.m.daten, *name, size)) {
    File::Remove(path);
    bout.outstr("Could not write attachment data.\r\n");
    return;
  }
  if (!set_has_attachment(mail, true)) {
    list.Remove(mail.m.daten);
    File::Remove(path);
    bout.outstr("Mail file changed; try again.\r\n");
    return;
  }
  sysoplog(fmt::format("Attached {} ({} bytes) in message to {}", *name, size, recipient(mail.m)));
  bout.outstr("File attached.\r\n");
}

void attach_to_mail(SentMail& mail) {
  if (mail.m.status & status_file) {
    bout.outstr("|#6File already attached, (D)elete, (O)verwrite, or (Q)uit? : ");
    const auto ch = onek("QDO");
    if (ch == 'Q' || !remove_attachment(mail) || ch == 'D') {
      return;
    }
  }
  add_attachment(mail);
}

// Returns true to go on to the next mail, or false to quit.
bool show_mail(SentMail& mail, bool allow_next) {
  while (!a()->sess().hangup()) {
    show_header(mail.m);
    bout.print("|#9(R)ead, (A)ttach, {}(Q)uit : ", allow_next ? "(N)ext, " : "");
    switch (onek(allow_next ? "QRAN" : "QRA")) {
    case 'A':
      attach_to_mail(mail);
      break;
    case 'N':
      return true;
    case 'R':
      read_mail(mail);
      break;
    default:
      return false;
    }
  }
  return false;
}

} // namespace

void attach_file(int mode) {
  bout.nl();
  auto sent = read_sent_mail();
  if (sent.empty()) {
    bout.outstr("\r\nNo mail.\r\n");
    return;
  }
  for (auto& mail : sent) {
    if (!show_mail(mail, mode == 0)) {
      return;
    }
  }
}
