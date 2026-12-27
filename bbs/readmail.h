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
/**************************************************************************/
#ifndef INCLUDED_BBS_READMAIL_H
#define INCLUDED_BBS_READMAIL_H

#include "sdk/vardec.h"

#include <functional>
#include <optional>
#include <vector>

namespace wwiv::sdk::msgapi {
class WWIVEmail;
}

/**
 * A list of mail, such as the mail to a user, as it was when it was listed. The mail file is only
 * open during a call, so other nodes may delete or move mail in between. Each call finds the mail
 * again if it moved.
 */
class MailList {
public:
  MailList() = default;

  // Lists the mail to this user. Returns false if the mail can't be opened.
  [[nodiscard]] bool Load(int user_number);
  // Lists the mail that matches. Returns false if the mail can't be opened.
  [[nodiscard]] bool Load(const std::function<bool(const mailrec&)>& matches);

  [[nodiscard]] int size() const noexcept { return static_cast<int>(mail_.size()); }
  [[nodiscard]] bool empty() const noexcept { return mail_.empty(); }

  // Reads the mail at index num. Returns false, and leaves m alone, if it isn't there any more or
  // can't be opened. The other calls then leave it alone too.
  // If it's there, while_open is called before the mail file is closed. Read the text there, since
  // other nodes can't delete the mail and reuse the space of its text until then.
  [[nodiscard]] bool read(int num, mailrec& m, const std::function<void()>& while_open = {});
  // True if the last read failed because the mail can't be opened, so the mail may still be there.
  // Opening it can take a while to fail, so don't go on to the next mail.
  [[nodiscard]] bool open_failed() const noexcept { return open_failed_; }
  // Adds these bits, such as status_seen, to the status of the mail.
  bool add_status(int num, uint8_t status);
  // Leaves the mail alone from now on, as if it were gone.
  void drop(int num);
  // Deletes the mail, but not its attached file. Returns the header as it was when it was deleted,
  // or nothing if it wasn't.
  std::optional<mailrec> Delete(int num);

private:
  struct entry_t {
    // The record in email.dat, or -1 once the mail is gone or couldn't be opened.
    int recno;
    mailrec m;
  };
  // Updates the entry from the file. Returns false if the mail is gone.
  static bool find(wwiv::sdk::msgapi::WWIVEmail& email, entry_t& e);
  std::vector<entry_t> mail_;
  bool open_failed_{false};
};

// Deletes the mail and its attached file, or tells the user that it can't.
bool delete_mail(MailList& mail, int num, bool ask_about_file);
void readmail(bool newmail_only);
int check_new_mail(int user_number);

#endif
