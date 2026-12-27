/**************************************************************************/
/*                                                                        */
/*                            WWIV Version 5                              */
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
#ifndef INCLUDED_SDK_EMAIL_WWIV_H
#define INCLUDED_SDK_EMAIL_WWIV_H

#include "core/datafile.h"
#include "sdk/config.h"
#include "sdk/msgapi/message.h"
#include "sdk/msgapi/type2_text.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace wwiv::sdk::msgapi {

class WWIVMessageApi;

class EmailData {
public:
  EmailData() = default;

  /** The title for this email */
  std::string title;
  /** 
   * The full text of this email 
   * Expects data.text is of the form:
   * SENDER_NAME<cr/lf>DATE_STRING<cr/lf>MESSAGE_TEXT.
   */
  std::string text;
  /** Anonymous settings for this email. 0 for normal */
  uint8_t anony = 0;
  /** The user this email should be sent to (to username) */
  uint16_t user_number = 0;
  /** The system to send this email. 0 for local. (to system) */
  uint16_t system_number = 0;
  /** The user this email should be sent from. */
  uint16_t from_user = 0;
  /** The system that sent this email. 0 for local. */
  uint16_t from_system = 0;
  /** The network number that sent this email.*/
  int from_network_number = 0;
  /** The time stamp for this email. */
  daten_t daten = 0;
};

class WWIVEmail : private Type2Text {
public:
  WWIVEmail(const wwiv::sdk::Config& config, const std::filesystem::path& data_filename,
            const std::filesystem::path& text_filename, int max_net_num);

  bool Close();

  /** False if the mail could not be opened, such as when another node has it open. */
  [[nodiscard]] bool is_open() const noexcept { return open_; }

  bool AddMessage(EmailData& data);

  /**
   * Adds the same local mail for each of these users, sharing one copy of the text.
   * data.user_number and data.system_number aren't used.
   * Returns the users that it was added for, which is none of them if the text can't be saved.
   */
  [[nodiscard]] std::vector<uint16_t> AddMultiMail(const EmailData& data,
                                                   const std::vector<uint16_t>& user_numbers);

  /**
   * Adds the record of a mail whose text is saved already, using the record of deleted mail at the
   * end if there is one. This doesn't update any counts.
   */
  [[nodiscard]] bool AddRecord(const mailrec& m);

  /** Total number of active email messages in the system. */
  [[nodiscard]] int number_of_messages();
  /** Total number of email records in the system. This includes any deleted messages. */
  [[nodiscard]] int number_of_email_records() const;

  /** Temporary API to read the header from an email message. */
  bool read_email_header(int email_number, mailrec& m);
  /** Temporary API to read the header and text from an email message. */
  bool read_email_header_and_text(int email_number, mailrec& m, std::string& text);
  /**
   * Reads the header of an email again, to see whether it's still there. m is the header that was
   * read before. If the record holds other mail now, because this email was deleted, this returns
   * false and leaves m alone. Otherwise m is updated.
   * Other nodes can't delete the email while this object is open, so read its text before closing.
   */
  [[nodiscard]] bool reread_email_header(int email_number, mailrec& m);
  /**
   * Marks whether a file is attached to this email (see EmailAttachments).
   * m is the header that was read before. If the record holds other mail now, because this email
   * was deleted, this changes nothing and returns false. Otherwise m is updated.
   */
  [[nodiscard]] bool set_has_attachment(int email_number, mailrec& m, bool attached);
  /**
   * Adds these bits, such as status_seen, to the status of this email. Like set_has_attachment,
   * this changes nothing and returns false if the record holds other mail now.
   */
  [[nodiscard]] bool add_status(int email_number, mailrec& m, uint8_t status);
  /** Deletes an email by number */
  bool DeleteMessage(int email_number);
  /**
   * Removes the records of deleted mail from the file, so the numbers of the other mail change.
   * Returns false if the file couldn't be changed.
   */
  bool RemoveDeletedRecords();
  /** Delete all email to a specified user */
  bool DeleteAllMailToOrFrom(int user_number);

private:
  // Fills in everything but the location of the text.
  [[nodiscard]] mailrec create_mailrec(const EmailData& data) const;
  [[nodiscard]] std::optional<messagerec> save_text(std::string text);
  // Adds and then removes bits of the status.
  bool change_status(int email_number, mailrec& m, uint8_t add, uint8_t remove);
  const Config& config_;
  const std::filesystem::path data_filename_;
  core::DataFile<mailrec> mail_file_;
  bool open_{false};
  const int max_net_num_{-1};

  static constexpr uint8_t STORAGE_TYPE = 2;
};

}  // namespace

#endif
