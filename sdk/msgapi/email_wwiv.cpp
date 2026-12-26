/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2015-2022, WWIV Software Services             */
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
#include "sdk/msgapi/email_wwiv.h"

#include "core/datafile.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace wwiv::sdk::msgapi {

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

constexpr char CD = 4;
constexpr char CZ = 26;

WWIVEmail::WWIVEmail(const Config& config, const std::filesystem::path& data_filename,
                     const std::filesystem::path& text_filename, int max_net_num)
  : Type2Text(text_filename), 
    config_(config), data_filename_(data_filename),
    mail_file_(data_filename_, File::modeBinary | File::modeReadWrite, File::shareDenyReadWrite),
    max_net_num_(max_net_num) {
  open_ = mail_file_ && File::Exists(data_filename);
}

bool WWIVEmail::Close() {
  open_ = false;
  return true;
}

static bool modify_email_waiting(const Config& config, uint16_t email_usernum, int delta) {

  if (UserManager um(config); auto o = um.readuser(email_usernum)) {
    auto u = o.value();
    // The count is stored in a byte.
    const auto n = std::clamp(u.email_waiting() + delta, 0, 255);
    u.email_waiting(n);
    if (!um.writeuser(&u, email_usernum)) {
      return false;
    }
    return true;
  }
  return false;
}

static bool increment_mail_sent_today(const Config& config, uint16_t email_usernum) {
  statusrec_t statusrec{};
  DataFile<statusrec_t> file(FilePath(config.datadir(), STATUS_DAT),
                             File::modeBinary | File::modeReadWrite);
  if (!file) {
    return false;
  }
  if (!file.Read(0, &statusrec)) {
    return false;
  }
  if (email_usernum == 1) {
    ++statusrec.fbacktoday;
  } else {
    ++statusrec.emailtoday;
  }
  return file.Write(0, &statusrec);
}

// Updates the counts for mail that was added. The mail is there even if this fails.
static void increment_email_counters(const Config& config, uint16_t email_usernum) {
  if (!increment_mail_sent_today(config, email_usernum)) {
    LOG(ERROR) << "Unable to update the mail sent today in " << STATUS_DAT;
  }
  // Without this, the user isn't told about the mail at logon.
  if (!modify_email_waiting(config, email_usernum, 1)) {
    LOG(ERROR) << "Unable to update the mail waiting for user #" << email_usernum;
  }
}

mailrec WWIVEmail::create_mailrec(const EmailData& data) const {
  mailrec m{};
  to_char_array(m.title, data.title);
  m.anony = data.anony;
  m.fromsys = data.from_system;
  m.fromuser = data.from_user;
  m.tosys = data.system_number;
  m.touser = data.user_number;
  m.status = 0;
  m.daten = data.daten;

  if (m.fromsys && max_net_num_ > 1) {
    // always trim to WWIV_MESSAGE_TITLE_LENGTH now.
    m.title[71] = '\0';
    m.status |= status_new_net;
    m.network.network_msg.net_number = static_cast<int8_t>(data.from_network_number);
  }
  return m;
}

std::optional<messagerec> WWIVEmail::save_text(std::string text) {
  // WWIV 4.x requires a control-Z to terminate the message, WWIV 5.x
  // does not, and removes it on read.
  if (!text.ends_with(CZ)) {
    text.push_back(CZ);
  }
  return savefile(text);
}

// Expects data.text is of the form:
// SENDER_NAME<cr/lf>DATE_STRING<cr/lf>MESSAGE_TEXT.
bool WWIVEmail::AddMessage(EmailData& data) {
  auto m = create_mailrec(data);
  const auto msg = save_text(data.text);
  if (!msg) {
    return false;
  }
  m.msg = msg.value();
  if (!AddRecord(m)) {
    // Nothing uses the text.
    (void)remove_link(m.msg);
    return false;
  }
  increment_email_counters(config_, m.touser);
  return true;
}

std::vector<uint16_t> WWIVEmail::AddMultiMail(const EmailData& data,
                                              const std::vector<uint16_t>& user_numbers) {
  if (!open_ || user_numbers.empty()) {
    return {};
  }
  auto m = create_mailrec(data);
  m.tosys = 0;
  m.status |= status_multimail;
  const auto msg = save_text(data.text);
  if (!msg) {
    return {};
  }
  m.msg = msg.value();

  std::vector<uint16_t> added;
  for (const auto user_number : user_numbers) {
    m.touser = user_number;
    if (AddRecord(m)) {
      increment_email_counters(config_, user_number);
      added.push_back(user_number);
    }
  }
  if (added.empty()) {
    // Nothing uses the text.
    (void)remove_link(m.msg);
  }
  return added;
}

static bool is_mailrec_deleted(const mailrec& h) {
  return h.tosys == 0 && h.touser == 0 && h.daten == 0xffffffff;
}

/** Total number of email messages in the system. */
int WWIVEmail::number_of_messages() {
  if (const auto num = mail_file_.number_of_records(); num == 0) {
    return 0;
  }
  std::vector<mailrec> headers;
  mail_file_.Seek(0);
  if (!mail_file_.ReadVector(headers)) {
    // WTF
    return false;
  }
  int count = 0;
  for (const auto& h : headers) {
    if (!is_mailrec_deleted(h)) {
      ++count;
    }
  }
  return count;
}

int WWIVEmail::number_of_email_records() const {
  if (!open_ || !mail_file_) {
    return 0;
  }
  return static_cast<int>(mail_file_.number_of_records());
}

/** Temporary API to read the header from an email message. */
bool WWIVEmail::read_email_header(int email_number, mailrec& m) {
  if (!open_) {
    return false;
  }
  if (mail_file_.number_of_records() == 0) {
    return false;
  }
  if (!mail_file_.Read(email_number, &m)) {
    return false;
  }
  if (is_mailrec_deleted(m)) {
    return false;
  }
  return true;
}

/** Temporary API to read the header and text from an email message. */
bool WWIVEmail::read_email_header_and_text(int email_number, mailrec& m, std::string& text) {
  if (!read_email_header(email_number, m)) {
    return false;
  }
  auto o =  readfile(m.msg);
  if (!o) {
    return false;
  }
  text = o.value();
  return true;
}

static bool is_same_mail(const mailrec& a, const mailrec& b) {
  // The status and title can change while someone looks at the mail.
  return a.tosys == b.tosys && a.touser == b.touser && a.fromsys == b.fromsys &&
         a.fromuser == b.fromuser && a.daten == b.daten &&
         a.msg.storage_type == b.msg.storage_type && a.msg.stored_as == b.msg.stored_as;
}

bool WWIVEmail::reread_email_header(int email_number, mailrec& m) {
  mailrec current{};
  if (!read_email_header(email_number, current) || !is_same_mail(current, m)) {
    return false;
  }
  m = current;
  return true;
}

bool WWIVEmail::change_status(int email_number, mailrec& m, uint8_t add, uint8_t remove) {
  auto current = m;
  if (!reread_email_header(email_number, current)) {
    return false;
  }
  current.status |= add;
  current.status &= ~remove;
  if (!mail_file_.Write(email_number, &current)) {
    return false;
  }
  m = current;
  return true;
}

bool WWIVEmail::set_has_attachment(int email_number, mailrec& m, bool attached) {
  return attached ? change_status(email_number, m, status_file, 0)
                  : change_status(email_number, m, 0, status_file);
}

bool WWIVEmail::add_status(int email_number, mailrec& m, uint8_t status) {
  return change_status(email_number, m, status, 0);
}

/** Deletes an email by number */
bool WWIVEmail::DeleteMessage(int email_number) {
  if (!open_) { return false; }
  const auto num_records = static_cast<decltype(email_number)>(mail_file_.number_of_records());
  if (num_records == 0 || email_number > num_records) {
    return false;
  }

  mailrec m{};
  if (!mail_file_.Read(email_number, &m)) {
    return false;
  }

  if (m.touser == 0 && m.tosys == 0) {
    // Already deleted.
    return true;
  }

  // Multi-mail and carbon copies share one copy of the text, and carbon copies aren't
  // marked as sharing it. So free the text only when no other mail uses it.
  auto shared = false;
  for (auto i = 0; i < num_records && !shared; i++) {
    if (i == email_number) {
      continue;
    }
    mailrec m1{};
    if (!mail_file_.Read(i, &m1)) {
      continue;
    }
    shared = m.msg.stored_as == m1.msg.stored_as && m.msg.storage_type == m1.msg.storage_type &&
             m1.daten != 0xffffffff;
  }
  if (!shared) {
    (void) remove_link(m.msg);
  }

  if (m.tosys == 0) {
    modify_email_waiting(config_, m.touser, -1);
  }

  // Clear out the email record and write it back to EMAIL.DAT
  // so the slot may be reused later.
  m.touser = 0;
  m.tosys = 0;
  m.daten = 0xffffffff;
  m.msg.storage_type = 0;
  m.msg.stored_as = 0xffffffff;
  return mail_file_.Write(email_number, &m);
}

bool WWIVEmail::RemoveDeletedRecords() {
  if (!open_) {
    return false;
  }
  std::vector<mailrec> headers;
  if (!mail_file_.Seek(0) || !mail_file_.ReadVector(headers)) {
    return false;
  }
  if (std::erase_if(headers, [](const mailrec& m) { return m.tosys == 0 && m.touser == 0; }) == 0) {
    return true;
  }
  if (!mail_file_.Seek(0) || !mail_file_.WriteVector(headers)) {
    return false;
  }
  // Keep the file open, so that no other node can add mail before it's shortened.
  return mail_file_.file().set_length(ssize(headers) *
                                      static_cast<File::size_type>(sizeof(mailrec)));
}

bool WWIVEmail::DeleteAllMailToOrFrom(int user_number) {
  if (user_number <= 1) {
    // You can not take command.
    return false;
  }
  std::vector<mailrec> headers;
  mail_file_.Seek(0);
  if (!mail_file_.ReadVector(headers)) {
    // WTF
    return false;
  }
  for (auto i = 0; i < ssize(headers); i++) {
    if (const auto& m = at(headers, i);
        (m.tosys == 0 && m.touser == user_number) || (m.fromsys == 0 && m.fromuser == user_number)) {
      DeleteMessage(i);
    }
  }
  return true;
}

// Implementation Details

bool WWIVEmail::AddRecord(const mailrec& m) {
  if (!open_) {
    return false;
  }
  auto recno = 0;
  if (const auto max_size = static_cast<int>(mail_file_.number_of_records()); max_size > 0) {
    mailrec temprec{};
    recno = max_size - 1;
    mail_file_.Read(recno, &temprec);
    while (recno > 0 && temprec.tosys == 0 && temprec.touser == 0) {
      --recno;
      mail_file_.Read(recno, &temprec);
    }
    if (temprec.tosys || temprec.touser) {
      ++recno;
    }
  }

  return mail_file_.Write(recno, &m);
}

} // namespace wwiv
