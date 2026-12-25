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
#include "bbs/multmail.h"

#include "bbs/bbs.h"
#include "bbs/email_fixture.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/names.h"
#include "sdk/status.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <filesystem>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;

// These pin down what multi-mail does today, so it can move to sdk/msgapi without changing it.
class MultiMailTest : public EmailFixture {
protected:
  std::string MultiMail(const std::string& keys) {
    SetEditorText("Body");
    return Run(keys, slash_e);
  }

  static void AddMailingList(const std::string& filename) {
    TextFile file(FilePath(a()->config()->datadir(), filename), "wt");
    file.Write("user2\nuser3\n");
  }

  // Picks title, after answering whether to show the recipients in the mail.
  static constexpr char kSend[] = "ENHello\r";
  static constexpr char kSendShowAll[] = "EYHello\r";
};

TEST_F(MultiMailTest, Send) {
  MultiMail(std::string("A2\r3\r\r") + kSend);
  const auto m = mail();
  ASSERT_EQ(2u, m.size());
  EXPECT_EQ(2, m[0].touser);
  EXPECT_EQ(3, m[1].touser);
  for (const auto& r : m) {
    EXPECT_STREQ("Hello", r.title);
    EXPECT_EQ(1, r.fromuser);
    EXPECT_EQ(0, r.fromsys);
    EXPECT_EQ(0, r.tosys);
    EXPECT_EQ(status_multimail, r.status);
  }
  // They share one copy of the text.
  EXPECT_EQ(m[0].msg.stored_as, m[1].msg.stored_as);
  EXPECT_EQ(m[0].daten, m[1].daten);
  const auto t = text(m[0]);
  EXPECT_TRUE(t.starts_with("User1 #1 @1\r\n")) << t;
  EXPECT_TRUE(t.ends_with("Body\r\n\x03"
                          "7----\r\n\x03"
                          "7----\r\n\x03"
                          "2Mail Sent to 2 Addresses!\r\n"))
      << t;

  EXPECT_EQ(1, ReadUser(2).email_waiting());
  EXPECT_EQ(1, ReadUser(3).email_waiting());
  EXPECT_EQ(2, a()->user()->email_sent());
  EXPECT_EQ(2, a()->user()->email_today());
  EXPECT_EQ(2, a()->status_manager()->get_status()->email_today());
}

TEST_F(MultiMailTest, ShowRecipients) {
  User user;
  user.set_name("USER4");
  a()->users()->writeuser(&user, 4);
  a()->names()->Add("USER4", 4);
  MultiMail(std::string("A1\r2\r3\r4\r\r") + kSendShowAll);
  const auto m = mail();
  ASSERT_EQ(4u, m.size());
  const auto t = text(m[0]);
  EXPECT_TRUE(
      t.ends_with("Body\r\n"
                  "\x03"
                  "7----\r\n"
                  "\x03"
                  "6CC: \x03"
                  "1User1 #1                User2 #2                User3 #3                "
                  "\r\n\x03"
                  "1    User4 #4                \r\n\x03"
                  "7----\r\n\x03"
                  "2Mail Sent to 4 Addresses!\r\n"))
      << t;
}

// Mail to user 1 counts as feedback.
TEST_F(MultiMailTest, Feedback) {
  MultiMail(std::string("A1\r2\r\r") + kSend);
  EXPECT_EQ(2u, mail().size());
  EXPECT_EQ(1, a()->user()->feedback_sent());
  EXPECT_EQ(1, a()->user()->feedback_today());
  EXPECT_EQ(1, a()->user()->email_sent());
}

// Deleted records at the end of the file are used again, but not those before other mail.
TEST_F(MultiMailTest, ReusesDeletedRecordsAtEnd) {
  mailrec deleted{};
  deleted.daten = 0xffffffff;
  AddRecord(deleted);
  AddMail("keep", 2);
  AddRecord(deleted);
  AddRecord(deleted);
  AddRecord(deleted);
  MultiMail(std::string("A2\r3\r\r") + kSend);
  const auto m = mail();
  ASSERT_EQ(5u, m.size());
  EXPECT_EQ(0, m[0].touser);
  EXPECT_STREQ("keep", m[1].title);
  EXPECT_EQ(2, m[2].touser);
  EXPECT_EQ(3, m[3].touser);
  EXPECT_EQ(0, m[4].touser);
}

// Nobody is told that they have mail.
TEST_F(MultiMailTest, TextFileCantBeSaved) {
  std::filesystem::create_directories(a()->config()->msgsdir() / "email.dat");
  const auto out = MultiMail(std::string("A2\r\r") + kSend);
  EXPECT_TRUE(out.contains("Unable to save the message"));
  EXPECT_TRUE(mail().empty());
  EXPECT_EQ(0, ReadUser(2).email_waiting());
}

TEST_F(MultiMailTest, List_NoDuplicates) {
  const auto out = MultiMail("A2\r2\r\rQ");
  EXPECT_TRUE(out.contains("Already in list"));
  EXPECT_TRUE(out.contains("List: 1"));
  EXPECT_TRUE(mail().empty());
}

TEST_F(MultiMailTest, List_Delete) {
  MultiMail(std::string("A2\r3\r\rD1\r") + kSend);
  const auto m = mail();
  ASSERT_EQ(1u, m.size());
  EXPECT_EQ(3, m[0].touser);
}

TEST_F(MultiMailTest, List_RefusedUsers) {
  auto full = ReadUser(2);
  full.email_waiting(21);
  a()->users()->writeuser(&full, 2);
  auto deleted = ReadUser(3);
  deleted.set_inact(User::userDeleted);
  a()->users()->writeuser(&deleted, 3);
  const auto out = MultiMail("A2\r3\r9\r\rEQ");
  EXPECT_TRUE(out.contains("Mailbox full"));
  EXPECT_TRUE(out.contains("Unknown user"));
  EXPECT_TRUE(out.contains("Need to specify some users first"));
  EXPECT_TRUE(mail().empty());
}

TEST_F(MultiMailTest, List_FollowsForwarding) {
  auto user = ReadUser(2);
  user.forward_usernum(3);
  a()->users()->writeuser(&user, 2);
  MultiMail(std::string("A2\r\r") + kSend);
  const auto m = mail();
  ASSERT_EQ(1u, m.size());
  EXPECT_EQ(3, m[0].touser);
}

TEST_F(MultiMailTest, MailingList) {
  AddMailingList("staff.mml");
  AddMailingList("a_longer_name.mml");
  const auto out = MultiMail(std::string("MSTAFF\r") + kSend);
  EXPECT_TRUE(out.contains("a_longer_name\r\n")) << out;
  EXPECT_FALSE(out.contains(".mml"));
  const auto m = mail();
  ASSERT_EQ(2u, m.size());
  EXPECT_EQ(2, m[0].touser);
  EXPECT_EQ(3, m[1].touser);
}

TEST_F(MultiMailTest, MailingList_LongName) {
  AddMailingList("a_longer_name.mml");
  EXPECT_TRUE(MultiMail("MA_LONGER_NAME\rQ").contains("List: 2"));
}

TEST_F(MultiMailTest, MailingList_NotFound) {
  EXPECT_TRUE(MultiMail("MQ").contains("No mailing lists available"));
  AddMailingList("staff.mml");
  EXPECT_TRUE(MultiMail("MOTHER\rQ").contains("Unknown mailing list"));
}

TEST_F(MultiMailTest, NotAllowed) {
  a()->user()->email_today(20);
  EXPECT_TRUE(MultiMail("").contains("Too much mail sent today"));
  a()->user()->email_today(0);
  a()->user()->set_restrict(User::restrictEmail);
  EXPECT_TRUE(MultiMail("").contains("You can't send mail"));
}
