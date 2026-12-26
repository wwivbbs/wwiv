/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                Copyright (C)2026, WWIV Software Services               */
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
#ifndef INCLUDED_BBS_EMAIL_FIXTURE_H
#define INCLUDED_BBS_EMAIL_FIXTURE_H

#include "bbs/bbs_helper.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

/**
 * A BBS with three users, USER1 to USER3, and one network, NetA, where it's @1. USER1 is online.
 * Tests put mail in data/email.dat, answer the prompts with Run, and check the files.
 */
class EmailFixture : public ::testing::Test {
protected:
  void SetUp() override;
  void TearDown() override;

  // Runs fn and returns what it displayed. Each key is typed only once fn waits for one, because
  // keys that are already there when a message is displayed are lost. If fn wants more keys than
  // there are, the test fails, and the user hangs up so it doesn't wait forever.
  std::string Run(const std::string& keys, const std::function<void()>& fn);

  // Has the next Run call fn just before it types key for the first time, as if another node did
  // something while the user was at the prompt.
  void BeforeKey(char key, std::function<void()> fn);

  // Has the online user use the sysop's commands.
  static void MakeSysop();

  // Adds mail to USER1 from user_number, or from user_number @system_number.
  static mailrec AddMail(const std::string& title, uint16_t user_number,
                         uint16_t system_number = 0);
  static mailrec NewMail(const std::string& title, uint16_t to_user, uint16_t from_user,
                         uint16_t from_system);
  static void AddRecord(const mailrec& m);
  static void AddAttachment(const mailrec& m, const std::string& filename);

  // Everything in data/email.dat, including the records of deleted mail.
  static std::vector<mailrec> mail();
  // The titles of the mail to a user.
  static std::vector<std::string> titles(int user_number);
  static std::string text(const mailrec& m);
  // True if msgs/email.dat has no text in it: the next message gets the first block.
  static bool text_file_is_empty();
  // The short messages that are waiting for a user.
  static std::vector<std::string> short_messages(int user_number);
  // The packets in one of the network's files, p0 or p1, as their main type and destination user.
  static std::vector<std::pair<int, int>> packets(const std::string& prefix = "p0");
  static std::vector<filestatusrec> attachments();
  static wwiv::sdk::User ReadUser(int user_number);

  // Writes the text that the message editor uses, instead of asking for it.
  static void SetEditorText(const std::string& text);

  using Strings = std::vector<std::string>;
  BbsHelper helper;

private:
  // Called when the BBS waits for a key.
  void TypeNextKey();
  std::string keys_;
  char before_key_{0};
  std::function<void()> before_key_fn_;
};

#endif
