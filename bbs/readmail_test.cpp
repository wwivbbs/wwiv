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
#include "bbs/readmail.h"

#include "bbs/bbs.h"
#include "bbs/email.h"
#include "bbs/email_fixture.h"
#include "bbs/lilo.h"
#include "bbs/message_file.h"
#include "bbs/misccmd.h"
#include "bbs/qwk/qwk_email.h"
#include "bbs/qwk/qwk_struct.h"
#include "bbs/subacc.h"
#include "bbs/sysopf.h"
#include "common/output.h"
#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/names.h"
#include "sdk/net/networks.h"
#include "sdk/net/packets.h"
#include "sdk/status.h"
#include "sdk/subxtr.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::strings;

// These pin down what readmail does today, so it can move to sdk/msgapi without changing it.
class ReadMailTest : public EmailFixture {
protected:
  // Reads mail, answering the prompts with keys, and returns what was displayed.
  std::string Read(const std::string& keys, bool newmail_only = false) {
    return Run(keys, [&] { readmail(newmail_only); });
  }

  static bool seen(const mailrec& m) { return (m.status & status_seen) != 0; }
};

TEST_F(ReadMailTest, NoFile) {
  a()->user()->email_waiting(5);
  EXPECT_TRUE(Read("").contains("You have no mail"));
  EXPECT_EQ(0, a()->user()->email_waiting());
}

TEST_F(ReadMailTest, OnlyOwnMail) {
  AddRecord(NewMail("to user 2", 2, 3, 0));
  auto outbound = NewMail("to another system", 1, 1, 0);
  outbound.tosys = 2;
  AddRecord(outbound);
  a()->user()->email_waiting(5);
  EXPECT_TRUE(Read("").contains("You have no mail"));
  EXPECT_EQ(0, a()->user()->email_waiting());
}

// With one mail there's no list to pick from.
TEST_F(ReadMailTest, One) {
  AddRecord(NewMail("to user 2", 2, 3, 0));
  AddMail("hello", 2);
  a()->user()->email_waiting(5);
  const auto out = Read("Q");
  EXPECT_FALSE(out.contains("You have mail from"));
  EXPECT_TRUE(out.contains("Text of hello")) << out;
  EXPECT_EQ(1, a()->user()->email_waiting());
  const auto m = mail();
  ASSERT_EQ(2u, m.size());
  EXPECT_FALSE(seen(m[0]));
  EXPECT_TRUE(seen(m[1]));
}

TEST_F(ReadMailTest, List_PickOne) {
  AddMail("first", 2);
  AddMail("second", 3);
  AddMail("third", 2, 2);
  const auto out = Read("2\rQ");
  EXPECT_TRUE(out.contains("You have mail from"));
  EXPECT_TRUE(out.contains("User2 #2"));
  EXPECT_TRUE(out.contains("User3 #3"));
  EXPECT_TRUE(out.contains("2@2.NetA")) << out;
  EXPECT_FALSE(out.contains("Text of first"));
  EXPECT_TRUE(out.contains("Text of second"));
  const auto m = mail();
  EXPECT_FALSE(seen(m[0]));
  EXPECT_TRUE(seen(m[1]));
  EXPECT_FALSE(seen(m[2]));
}

TEST_F(ReadMailTest, List_Quit) {
  AddMail("first", 2);
  AddMail("second", 3);
  Read("Q");
  for (const auto& m : mail()) {
    EXPECT_FALSE(seen(m));
  }
}

// Leaves out the mail that was read before, and starts after it.
TEST_F(ReadMailTest, NewMailOnly) {
  auto old = NewMail("old", 1, 2, 0);
  old.status |= status_seen;
  AddRecord(old);
  AddMail("new", 3);
  const auto out = Read("\rQ", true);
  EXPECT_FALSE(out.contains("User2 #2"));
  EXPECT_FALSE(out.contains("Text of old"));
  EXPECT_TRUE(out.contains("Text of new"));
}

TEST_F(ReadMailTest, Anonymous) {
  auto m = NewMail("secret", 1, 2, 0);
  m.anony = anony_sender;
  AddRecord(m);
  AddMail("other", 3);
  const auto out = Read("1\rQ");
  EXPECT_TRUE(out.contains(">UNKNOWN<"));
  EXPECT_FALSE(out.contains("User2"));
}

TEST_F(ReadMailTest, Navigate) {
  for (const auto* title : {"first", "second", "third"}) {
    AddMail(title, 2);
  }
  const auto out = Read("1\r+-G3\r+");
  // first, second, first, third, and then there's nothing after the last one.
  std::vector<size_t> positions;
  size_t pos = 0;
  for (const auto* title : {"first", "second", "first", "third"}) {
    pos = out.find(StrCat("Text of ", title), pos);
    ASSERT_NE(std::string::npos, pos) << title;
    ++pos;
  }
}

class SourceVerifiedTest : public ReadMailTest {
protected:
  void AddVerified(uint16_t type) {
    auto m = NewMail("hello", 1, 1, 2);
    m.status |= status_source_verified;
    m.network.src_verified_msg.net_number = 0;
    m.network.src_verified_msg.source_verified_type = type;
    AddRecord(m);
  }
};

TEST_F(SourceVerifiedTest, NC) {
  AddVerified(1);
  const auto out = Read("Q");
  EXPECT_TRUE(out.contains("Source Verified Type 1 (From NC)")) << out;
}

TEST_F(SourceVerifiedTest, GC) {
  AddVerified(258);
  const auto out = Read("Q");
  EXPECT_TRUE(out.contains("Source Verified Type 258 (From GC-2)")) << out;
}

// As network2 of net38 saves it.
TEST_F(SourceVerifiedTest, WithoutNewNet) {
  auto m = NewMail("hello", 1, 1, 2);
  m.status = status_source_verified;
  m.network.src_verified_msg.source_verified_type = 1;
  AddRecord(m);
  const auto out = Read("Q");
  EXPECT_TRUE(out.contains("Source Verified Type 1 (From NC)")) << out;
}

TEST_F(SourceVerifiedTest, UnknownType) {
  AddVerified(0);
  const auto out = Read("Q");
  EXPECT_TRUE(out.contains("Source Verified (unknown type)")) << out;
}

TEST_F(SourceVerifiedTest, NotVerified) {
  AddMail("hello", 1, 2);
  const auto out = Read("Q");
  EXPECT_TRUE(out.contains("Text of hello")) << out;
  EXPECT_FALSE(out.contains("Source Verified")) << out;
}

TEST_F(ReadMailTest, TextMissing_StaysUnread) {
  auto m = NewMail("broken", 1, 2, 0);
  m.msg.stored_as = 0;
  AddRecord(m);
  EXPECT_TRUE(Read("Q").contains("Unable to read this message"));
  EXPECT_FALSE(seen(mail()[0]));
}

TEST_F(ReadMailTest, Delete) {
  AddMail("hello", 2);
  Read("DY");
  // The record stays in the file, marked as deleted.
  const auto m = mail();
  ASSERT_EQ(1u, m.size());
  EXPECT_EQ(0, m[0].touser);
  EXPECT_EQ(0, m[0].tosys);
  EXPECT_EQ(0xffffffff, m[0].daten);
  EXPECT_EQ(0xffffffff, m[0].msg.stored_as);
  EXPECT_TRUE(text_file_is_empty());
  EXPECT_EQ(0, ReadUser(1).email_waiting());
  const auto messages = short_messages(2);
  ASSERT_EQ(1u, messages.size());
  EXPECT_TRUE(messages[0].starts_with("User1 #1 @1 read your mail on ")) << messages[0];
}

TEST_F(ReadMailTest, Delete_No) {
  AddMail("hello", 2);
  Read("DNQ");
  EXPECT_EQ((Strings{"hello"}), titles(1));
  EXPECT_TRUE(short_messages(2).empty());
}

TEST_F(ReadMailTest, Delete_FromNetwork_TellsSender) {
  AddMail("hello", 2, 2);
  Read("DY");
  EXPECT_TRUE(titles(1).empty());
  EXPECT_TRUE(short_messages(2).empty());
  EXPECT_EQ((std::vector<std::pair<int, int>>{{main_type_ssm, 2}}), packets());
}

// Z deletes without telling the sender.
TEST_F(ReadMailTest, Zap) {
  MakeSysop();
  AddMail("first", 2);
  AddMail("second", 3);
  Read("1\rZQ");
  EXPECT_EQ((Strings{"second"}), titles(1));
  EXPECT_TRUE(short_messages(2).empty());
}

TEST_F(ReadMailTest, Delete_SharedText_KeepsText) {
  auto m = NewMail("everyone", 1, 3, 0);
  m.status |= status_multimail;
  AddRecord(m);
  m.touser = 2;
  AddRecord(m);
  Read("DY");
  EXPECT_TRUE(titles(1).empty());
  EXPECT_EQ((Strings{"everyone"}), titles(2));
  EXPECT_TRUE(text(mail()[1]).contains("Text of everyone"));
  EXPECT_FALSE(text_file_is_empty());
}

TEST_F(ReadMailTest, Delete_RemovesAttachment) {
  auto m = NewMail("hello", 1, 2, 0);
  m.status |= status_file;
  AddRecord(m);
  AddAttachment(m, "file.txt");
  const auto out = Read("DY");
  EXPECT_TRUE(out.contains("file.txt"));
  EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "file.txt")));
  const auto fsr = attachments();
  ASSERT_EQ(1u, fsr.size());
  EXPECT_EQ(0, fsr[0].id);
}

TEST_F(ReadMailTest, Purge) {
  MakeSysop();
  AddMail("one", 2);
  AddMail("two", 3);
  AddMail("three", 2);
  AddMail("same user number", 2, 2);
  Read("1\rPYQ");
  EXPECT_EQ((Strings{"two", "same user number"}), titles(1));
  EXPECT_EQ(2, ReadUser(1).email_waiting());
}

TEST_F(ReadMailTest, Forward_DeleteOriginal) {
  AddMail("hello", 2);
  Read("F3\rYY");
  EXPECT_TRUE(titles(1).empty());
  EXPECT_EQ((Strings{"hello"}), titles(3));
  for (const auto& m : mail()) {
    if (m.touser == 3) {
      // It's still from who wrote it.
      EXPECT_EQ(2, m.fromuser);
      EXPECT_EQ(0, m.fromsys);
      EXPECT_EQ(0, m.status);
      EXPECT_TRUE(text(m).contains("Text of hello"));
      EXPECT_TRUE(text(m).contains("Forwarded to User3 #3 @1 from User1 #1 @1."));
    }
  }
  EXPECT_EQ(1, ReadUser(3).email_waiting());
  const auto messages = short_messages(2);
  ASSERT_EQ(1u, messages.size());
  EXPECT_EQ("User1 #1 @1 forwarded your mail to User3 #3 @1", messages[0]);
}

TEST_F(ReadMailTest, Forward_KeepOriginal) {
  AddMail("hello", 2);
  Read("F3\rYN");
  EXPECT_EQ((Strings{"hello"}), titles(1));
  EXPECT_EQ((Strings{"hello"}), titles(3));
  for (const auto& m : mail()) {
    EXPECT_EQ(m.touser == 3, text(m).contains("Forwarded to"));
  }
}

TEST_F(ReadMailTest, Forward_ToNetwork) {
  AddMail("hello", 2);
  Read("F1@2.NetA\rYY");
  EXPECT_TRUE(titles(1).empty());
  // Since the original is deleted, it goes to the p1 file.
  EXPECT_EQ((std::vector<std::pair<int, int>>{{main_type_email, 1}}), packets("p1"));
  // Nothing uses the original or the copy.
  EXPECT_TRUE(text_file_is_empty());
}

TEST_F(ReadMailTest, Forward_ToSelf) {
  AddMail("hello", 2);
  EXPECT_TRUE(Read("F1\rQ").contains("Can't forward to yourself"));
  EXPECT_EQ((Strings{"hello"}), titles(1));
}

TEST_F(ReadMailTest, Forward_MultiMail) {
  auto m = NewMail("everyone", 1, 3, 0);
  m.status |= status_multimail;
  AddRecord(m);
  EXPECT_TRUE(Read("FQ").contains("Can't forward multimail"));
  EXPECT_EQ((Strings{"everyone"}), titles(1));
}

// A sends a reply and deletes the mail. The Return accepts "Re: hello" as the title.
TEST_F(ReadMailTest, Reply) {
  AddMail("hello", 2);
  SetEditorText("My answer");
  Read("A\r");
  EXPECT_TRUE(titles(1).empty());
  EXPECT_EQ((Strings{"Re: hello"}), titles(2));
  for (const auto& m : mail()) {
    if (m.touser == 2) {
      EXPECT_EQ(1, m.fromuser);
      EXPECT_TRUE(text(m).contains("My answer"));
    }
  }
  ASSERT_EQ(1u, short_messages(2).size());
}

// S sends a reply and keeps the mail.
TEST_F(ReadMailTest, Reply_KeepMail) {
  AddMail("hello", 2);
  SetEditorText("My answer");
  Read("S\r");
  EXPECT_EQ((Strings{"hello"}), titles(1));
  EXPECT_EQ((Strings{"Re: hello"}), titles(2));
  EXPECT_NE(0, mail()[0].status & status_replied);
  EXPECT_TRUE(short_messages(2).empty());
}

// The mailbox is full, so there's no reply, and the mail is kept.
TEST_F(ReadMailTest, Reply_NotSent_KeepsMail) {
  AddMail("hello", 2);
  auto user = ReadUser(2);
  user.email_waiting(100);
  a()->users()->writeuser(&user, 2);
  const auto out = Read("AQ");
  EXPECT_TRUE(out.contains("No mail sent"));
  EXPECT_EQ((Strings{"hello"}), titles(1));
  EXPECT_TRUE(short_messages(2).empty());
}

TEST_F(ReadMailTest, Purge_RemovesAttachment) {
  MakeSysop();
  AddMail("one", 2);
  auto m = NewMail("two", 1, 2, 0);
  m.status |= status_file;
  m.daten += 10;
  AddRecord(m);
  AddAttachment(m, "file.txt");
  Read("1\rPY");
  EXPECT_TRUE(titles(1).empty());
  EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "file.txt")));
  EXPECT_EQ(0, attachments().at(0).id);
}

// It starts at the first new mail, even if that comes before mail that was read.
TEST_F(ReadMailTest, NewMailOnly_BeforeOld) {
  AddMail("new", 3);
  auto old = NewMail("old", 1, 2, 0);
  old.status |= status_seen;
  AddRecord(old);
  const auto out = Read("\rQ", true);
  EXPECT_TRUE(out.contains("Text of new")) << out;
  EXPECT_FALSE(out.contains("Text of old"));
}

TEST_F(ReadMailTest, NewMailOnly_PickOne) {
  AddMail("first", 2);
  AddMail("second", 3);
  const auto out = Read("2\rQ", true);
  EXPECT_FALSE(out.contains("Text of first"));
  EXPECT_TRUE(out.contains("Text of second"));
}

// The sender may not know who the anonymous receiver is.
TEST_F(ReadMailTest, FormLetter_AnonymousReceiver) {
  MakeSysop();
  std::filesystem::create_directories(a()->config()->gfilesdir());
  TextFile(FilePath(a()->config()->gfilesdir(), "hi.frm"), "w").Write("A form letter\r\n");
  auto m = NewMail("hello", 1, 2, 0);
  m.anony = anony_receiver;
  AddRecord(m);
  Read("Ohi\rNN");
  EXPECT_TRUE(titles(1).empty());
  const auto messages = short_messages(2);
  ASSERT_EQ(1u, messages.size());
  EXPECT_TRUE(messages[0].starts_with(">UNKNOWN< read your mail on ")) << messages[0];
}

// A BBS without networks has local mail too.
TEST_F(ReadMailTest, Reply_NoNetworks) {
  ASSERT_TRUE(a()->nets().erase(0));
  AddMail("hello", 2);
  SetEditorText("My answer");
  const auto out = Read("A\r");
  EXPECT_FALSE(out.contains("Deleted network")) << out;
  EXPECT_TRUE(titles(1).empty());
  EXPECT_EQ((Strings{"Re: hello"}), titles(2));
  EXPECT_EQ(1u, short_messages(2).size());
}

TEST_F(ReadMailTest, Forward_NoNetworks) {
  ASSERT_TRUE(a()->nets().erase(0));
  AddMail("hello", 2);
  Read("F3\rYY");
  EXPECT_TRUE(titles(1).empty());
  ASSERT_EQ((Strings{"hello"}), titles(3));
  for (const auto& m : mail()) {
    if (m.touser == 3) {
      EXPECT_EQ(2, m.fromuser);
      EXPECT_EQ(0, m.fromsys);
    }
  }
  EXPECT_EQ(1u, short_messages(2).size());
}

TEST_F(ReadMailTest, MoveToSub) {
  MakeSysop();
  a()->init_file_areas_for_test();
  a()->config()->max_subs(64);
  Subs subs(a()->config()->datadir(), {}, 0);
  subboard_t s{};
  s.name = s.filename = "general";
  s.maxmsgs = 10;
  s.storage_type = 2;
  subs.add(s);
  ASSERT_TRUE(subs.Save());
  a()->init_message_areas_for_test();
  a()->init_conferences_for_test();
  a()->usub.clear();
  usersubrec u{};
  u.keys = "1";
  u.subnum = 0;
  a()->usub.push_back(u);
  a()->set_current_user_sub_num(0);
  helper.CreateStatusFile();

  const auto before = a()->status_manager()->get_status();
  AddMail("hello", 2);
  EXPECT_TRUE(Read("M1Q").contains("Message moved"));
  // The mail is still there.
  EXPECT_EQ((Strings{"hello"}), titles(1));
  ASSERT_TRUE(iscan(0));
  ASSERT_EQ(1, a()->GetNumMessagesInCurrentMessageArea());
  const auto p = *get_post(1);
  EXPECT_STREQ("hello", p.title);
  EXPECT_EQ(1, p.owneruser);
  EXPECT_NE(0u, p.qscan);
  EXPECT_TRUE(readfile(&p.msg, "general").value_or("").contains("Text of hello"));
  close_sub();

  // Mail from another system counts as a net post, not a local one.
  AddMail("from away", 2, 2);
  EXPECT_TRUE(Read("2\rM1Q").contains("Message moved"));
  const auto after = a()->status_manager()->get_status();
  EXPECT_EQ(before->msgs_today() + 2, after->msgs_today());
  EXPECT_EQ(before->localposts() + 1, after->localposts());
}

TEST_F(ReadMailTest, CheckNewMail) {
  EXPECT_EQ(0, check_new_mail(1));
  AddMail("one", 2);
  AddMail("two", 2);
  auto old = NewMail("old", 1, 2, 0);
  old.status |= status_seen;
  AddRecord(old);
  AddRecord(NewMail("other", 2, 1, 0));
  EXPECT_EQ(2, check_new_mail(1));
  EXPECT_EQ(1, check_new_mail(2));
}

// Another node may have changed the file since the mail was listed.
class MailListTest : public ReadMailTest {
protected:
  static void WriteMail(const std::vector<mailrec>& records) {
    File::Remove(FilePath(a()->config()->datadir(), EMAIL_DAT));
    for (const auto& m : records) {
      AddRecord(m);
    }
  }
  // Deletes the first mail, and adds mail between other users whose text takes its place.
  static void ReplaceMail() {
    const auto old = mail().at(0);
    ASSERT_TRUE(OpenEmailApi()->DeleteMessage(0));
    const auto m = NewMail("private", 2, 3, 0);
    ASSERT_EQ(old.msg.stored_as, m.msg.stored_as);
    AddRecord(m);
  }
  // The sender attaches a file to the first mail.
  static void AttachFile() {
    auto m = mail().at(0);
    AddAttachment(m, "file.txt");
    ASSERT_TRUE(OpenEmailApi()->set_has_attachment(0, m, true));
  }
  // Keeps the mail from being opened, without the wait for another node to close it.
  static void BreakMail() {
    const auto fn = FilePath(a()->config()->msgsdir(), EMAIL_DAT);
    File::Remove(fn);
    ASSERT_TRUE(std::filesystem::create_directories(fn));
  }
  static int Count(const std::string& s, const std::string& what) {
    auto count = 0;
    for (auto pos = s.find(what); pos != std::string::npos; pos = s.find(what, pos + 1)) {
      ++count;
    }
    return count;
  }
};

TEST_F(MailListTest, Moved) {
  AddMail("one", 2);
  AddMail("two", 3);
  MailList list;
  ASSERT_TRUE(list.Load(1));
  ASSERT_EQ(2, list.size());
  WriteMail({mail()[1]});

  mailrec m{};
  EXPECT_FALSE(list.read(0, m));
  EXPECT_STREQ("", m.title);
  EXPECT_TRUE(list.read(1, m));
  EXPECT_STREQ("two", m.title);
  EXPECT_TRUE(list.add_status(1, status_seen));
  EXPECT_TRUE(seen(mail()[0]));
  EXPECT_FALSE(list.Delete(0));
  EXPECT_EQ((Strings{"two"}), titles(1));
  EXPECT_TRUE(list.Delete(1));
  EXPECT_TRUE(titles(1).empty());
}

TEST_F(MailListTest, Delete) {
  AddMail("one", 2);
  AddMail("two", 3);
  a()->user()->email_waiting(2);
  MailList list;
  ASSERT_TRUE(list.Load(1));
  EXPECT_TRUE(list.Delete(0));
  EXPECT_EQ((Strings{"two"}), titles(1));
  // Both the user who is online and the one on disk.
  EXPECT_EQ(1, a()->user()->email_waiting());
  EXPECT_EQ(1, ReadUser(1).email_waiting());
  mailrec m{};
  EXPECT_FALSE(list.read(0, m));
  EXPECT_FALSE(list.Delete(0));
}

// Mail to user #1 on another system isn't waiting for user #1 here.
TEST_F(MailListTest, Delete_Outbound_KeepsEmailWaiting) {
  auto m = NewMail("outbound", 1, 1, 0);
  m.tosys = 2;
  AddRecord(m);
  a()->user()->email_waiting(2);
  MailList list;
  ASSERT_TRUE(list.Load([](const mailrec&) { return true; }));
  ASSERT_EQ(1, list.size());
  EXPECT_TRUE(list.Delete(0));
  EXPECT_EQ(2, a()->user()->email_waiting());
}

// At the WFC, the sysop is the current user, but nobody is online.
TEST_F(MailListTest, Delete_AtWfc) {
  AddMail("to the sysop", 2);
  AddRecord(NewMail("to user 2", 2, 3, 0));
  a()->user()->email_waiting(2);
  a()->sess().user_num(0);
  a()->sess().SetUserOnline(false);
  MailList list;
  ASSERT_TRUE(list.Load([](const mailrec&) { return true; }));
  ASSERT_EQ(2, list.size());
  EXPECT_TRUE(list.Delete(1));
  EXPECT_EQ(2, a()->user()->email_waiting());
  EXPECT_TRUE(list.Delete(0));
  EXPECT_EQ(1, a()->user()->email_waiting());
}

// Logging off on another node moves the mail to the front of the file.
TEST_F(MailListTest, Moved_WhileReading) {
  AddRecord(NewMail("to user 2", 2, 3, 0));
  AddMail("mine", 2);
  AddRecord(NewMail("to user 3", 3, 2, 0));
  BeforeKey('D', [] {
    const auto m = mail();
    WriteMail({m[1], m[2]});
  });
  const auto out = Read("DY");
  EXPECT_FALSE(out.contains("Mail got deleted")) << out;
  EXPECT_TRUE(titles(1).empty());
  EXPECT_EQ((Strings{"to user 3"}), titles(3));
}

TEST_F(MailListTest, Deleted_WhileReading) {
  AddMail("mine", 2);
  auto other = NewMail("private", 2, 3, 0);
  BeforeKey('D', [&] { WriteMail({other}); });
  const auto out = Read("DQ");
  EXPECT_TRUE(out.contains("Mail got deleted")) << out;
  EXPECT_TRUE(out.contains("MAIL DELETED")) << out;
  EXPECT_FALSE(out.contains("Text of private")) << out;
  EXPECT_EQ((Strings{"private"}), titles(2));
}

class QwkEmailTest : public MailListTest {
protected:
  void SetUp() override {
    MailListTest::SetUp();
    ASSERT_TRUE(helper.files().Mkdir("qwk"));
    helper.sess().dirs().qwk_directory(helper.files().DirName("qwk"));
    state.file = std::make_unique<DataFile<wwiv::bbs::qwk::qwk_record>>(
        FilePath(helper.sess().dirs().qwk_directory(), "MESSAGES.DAT"),
        File::modeReadWrite | File::modeBinary | File::modeCreateFile);
  }
  wwiv::bbs::qwk::qwk_state state{};
};

// Mail that comes in while the user downloads the packet isn't in it.
TEST_F(QwkEmailTest, Remove_KeepsNewMail) {
  AddMail("one", 2);
  AddMail("two", 3);
  AddRecord(NewMail("to user 2", 2, 3, 0));
  MailList list;
  Run("", [&] { list = wwiv::bbs::qwk::qwk_gather_email(&state); });
  EXPECT_EQ(2, list.size());
  AddMail("new", 2);
  wwiv::bbs::qwk::qwk_remove_email(list);
  EXPECT_EQ((Strings{"new"}), titles(1));
  EXPECT_EQ((Strings{"to user 2"}), titles(2));
}

// These bits mean something else in the status of a post, which kept such mail out of the packet.
TEST_F(QwkEmailTest, MultiMailAndSourceVerified) {
  for (const auto status : {status_multimail, status_source_verified}) {
    auto m = NewMail("hello", 1, 2, 0);
    m.status |= status;
    AddRecord(m);
  }
  MailList list;
  Run("", [&] { list = wwiv::bbs::qwk::qwk_gather_email(&state); });
  EXPECT_EQ(2, state.qwk_rec_num);
  EXPECT_LT(0, state.file->number_of_records());
  wwiv::bbs::qwk::qwk_remove_email(list);
  EXPECT_TRUE(titles(1).empty());
}

// Mail that isn't in the packet stays.
TEST_F(QwkEmailTest, TextMissing_KeepsMail) {
  auto m = NewMail("broken", 1, 2, 0);
  m.msg.stored_as = 0;
  AddRecord(m);
  AddMail("good", 2);
  MailList list;
  Run("", [&] { list = wwiv::bbs::qwk::qwk_gather_email(&state); });
  EXPECT_EQ(1, state.qwk_rec_num);
  wwiv::bbs::qwk::qwk_remove_email(list);
  EXPECT_EQ((Strings{"broken"}), titles(1));
}

TEST_F(QwkEmailTest, WriteError_KeepsMail) {
  AddMail("one", 2);
  AddMail("two", 3);
  // It's locked while it's open.
  state.file.reset();
  state.file = std::make_unique<DataFile<wwiv::bbs::qwk::qwk_record>>(
      FilePath(helper.sess().dirs().qwk_directory(), "MESSAGES.DAT"),
      File::modeReadOnly | File::modeBinary);
  MailList list;
  // It pauses after the error.
  helper.io()->push_local_keys("\r");
  const auto out = Run("", [&] { list = wwiv::bbs::qwk::qwk_gather_email(&state); });
  EXPECT_TRUE(state.abort);
  // It stops at the first error.
  const auto pos = out.find("Write error");
  ASSERT_NE(std::string::npos, pos) << out;
  EXPECT_EQ(std::string::npos, out.find("Write error", pos + 1)) << out;
  wwiv::bbs::qwk::qwk_remove_email(list);
  EXPECT_EQ((Strings{"one", "two"}), titles(1));
}

TEST_F(QwkEmailTest, NoMail) {
  MailList list;
  EXPECT_TRUE(Run("", [&] {
                list = wwiv::bbs::qwk::qwk_gather_email(&state);
              }).contains("You have no mail"));
  EXPECT_TRUE(list.empty());
}

// The sysop's mail reader, which starts at the newest mail.
class MailrTest : public MailListTest {
protected:
  std::string Mailr(const std::string& keys) {
    return Run(keys, [] { mailr(); });
  }
};

TEST_F(MailrTest, Browse) {
  AddMail("first", 2);
  AddRecord(NewMail("second", 3, 2, 0));
  const auto out = Mailr("R  ");
  const auto second = out.find("Text of second");
  ASSERT_NE(std::string::npos, second);
  const auto again = out.find("Text of second", second + 1);
  ASSERT_NE(std::string::npos, again);
  EXPECT_NE(std::string::npos, out.find("Text of first", again));
  EXPECT_TRUE(out.contains("User3 #3"));
  // Nobody read it yet.
  EXPECT_FALSE(seen(mail()[0]));
}

// Where it's from depends on the network it came in on, not the one that was current before.
TEST_F(MailrTest, UsesNetworkOfMail) {
  const auto dir = a()->nets()[0].dir;
  ASSERT_TRUE(a()->nets().insert(1, Network(network_type_t::internet, "NetB", dir, 1)));
  a()->set_net_num(0);
  auto m = NewMail("from the internet", 1, 2, 2);
  m.network.network_msg.net_number = 1;
  AddRecord(m);
  const auto out = Mailr(" ");
  EXPECT_TRUE(out.contains("Internet Mail and Newsgroups")) << out;
  EXPECT_EQ(0, a()->net_num());
}

TEST_F(MailrTest, Quit) {
  AddMail("first", 2);
  AddMail("second", 2);
  EXPECT_FALSE(Mailr("Q").contains("Text of first"));
}

TEST_F(MailrTest, Delete) {
  AddMail("first", 2);
  auto m = NewMail("second", 3, 2, 0);
  m.status |= status_file;
  AddRecord(m);
  AddAttachment(m, "file.txt");
  EXPECT_TRUE(Mailr("DQ").contains("file.txt"));
  EXPECT_TRUE(titles(3).empty());
  EXPECT_EQ((Strings{"first"}), titles(1));
  EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "file.txt")));
  EXPECT_EQ(0, attachments().at(0).id);
}

// This never ended if attach.dat had files, but not this one.
TEST_F(MailrTest, Delete_AttachmentNotListed) {
  auto other = NewMail("other", 3, 2, 0);
  other.daten += 100;
  AddAttachment(other, "other.txt");
  auto m = NewMail("hello", 1, 2, 0);
  m.status |= status_file;
  AddRecord(m);
  EXPECT_TRUE(Mailr("D").contains("Unknown or Missing"));
  EXPECT_TRUE(titles(1).empty());
  EXPECT_TRUE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "other.txt")));
}

TEST_F(MailrTest, ReadAgain_Replaced) {
  AddMail("mine", 2);
  BeforeKey('R', ReplaceMail);
  const auto out = Mailr("R");
  EXPECT_TRUE(out.contains("Mail got deleted")) << out;
  EXPECT_FALSE(out.contains("Text of private")) << out;
}

TEST_F(MailrTest, Delete_AttachedWhileReading) {
  AddMail("mine", 2);
  BeforeKey('D', AttachFile);
  Mailr("D");
  EXPECT_TRUE(titles(1).empty());
  EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "file.txt")));
  EXPECT_EQ(0, attachments().at(0).id);
}

TEST_F(MailrTest, CantOpen_Stops) {
  AddMail("first", 2);
  AddMail("second", 2);
  AddMail("third", 2);
  BeforeKey(' ', BreakMail);
  const auto out = Mailr(" ");
  EXPECT_EQ(1, Count(out, "Unable to open the mail")) << out;
}

// Deletes mail that the user sent.
class KillOldEmailTest : public MailListTest {
protected:
  void SetUp() override {
    MailListTest::SetUp();
    AddRecord(NewMail("first", 2, 1, 0));
    AddRecord(NewMail("not mine", 2, 3, 0));
    AddRecord(NewMail("second", 3, 1, 0));
  }
  std::string Kill(const std::string& keys) {
    return Run(keys, [] { kill_old_email(); });
  }
};

TEST_F(KillOldEmailTest, NewestFirst) {
  const auto out = Kill("YNN");
  EXPECT_LT(out.find("second"), out.find("first"));
  EXPECT_FALSE(out.contains("not mine"));
  // Who it's to, not who sent it.
  EXPECT_TRUE(out.contains("User2 #2")) << out;
  EXPECT_TRUE(out.contains("User3 #3")) << out;
  EXPECT_FALSE(out.contains("USER1")) << out;
}

TEST_F(KillOldEmailTest, OldestFirst) {
  const auto out = Kill("NNQ");
  EXPECT_LT(out.find("first"), out.find("second"));
}

TEST_F(KillOldEmailTest, ReadAndDelete) {
  const auto out = Kill("YRDQ");
  EXPECT_TRUE(out.contains("Text of second"));
  EXPECT_TRUE(out.contains("Mail deleted"));
  EXPECT_TRUE(titles(3).empty());
  EXPECT_EQ((Strings{"first", "not mine"}), titles(2));
}

TEST_F(KillOldEmailTest, Delete_RemovesAttachment) {
  auto m = NewMail("third", 2, 1, 0);
  m.status |= status_file;
  AddRecord(m);
  AddAttachment(m, "file.txt");
  EXPECT_TRUE(Kill("YDQ").contains("Mail and file deleted"));
  EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "file.txt")));
}

TEST_F(KillOldEmailTest, Read_Replaced) {
  BeforeKey('R', ReplaceMail);
  const auto out = Kill("NRQ");
  EXPECT_TRUE(out.contains("Mail got deleted")) << out;
  EXPECT_FALSE(out.contains("Text of private")) << out;
  // It goes on to the next one.
  EXPECT_TRUE(out.contains("second")) << out;
}

TEST_F(KillOldEmailTest, Delete_AttachedWhileReading) {
  BeforeKey('D', AttachFile);
  EXPECT_TRUE(Kill("NDQ").contains("Mail and file deleted"));
  EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "file.txt")));
  EXPECT_EQ(0, attachments().at(0).id);
}

TEST_F(KillOldEmailTest, CantOpen_Stops) {
  BeforeKey('R', BreakMail);
  const auto out = Kill("NR");
  EXPECT_EQ(1, Count(out, "Unable to open the mail")) << out;
  EXPECT_FALSE(out.contains("second")) << out;
}

// Going on to the next mail, instead of doing something with this one.
TEST_F(KillOldEmailTest, CantOpenNext_Stops) {
  // The question about the order takes Y.
  AddRecord(NewMail("third", 2, 1, 0));
  BeforeKey('N', BreakMail);
  const auto out = Kill("YN");
  EXPECT_EQ(1, Count(out, "Unable to open the mail")) << out;
  EXPECT_TRUE(out.contains("third")) << out;
}

TEST_F(KillOldEmailTest, Recipients) {
  auto m = NewMail("network", 5, 1, 0);
  m.tosys = 2;
  AddRecord(m);
  m = NewMail("secret", 3, 1, 0);
  m.anony = anony_receiver;
  AddRecord(m);
  const auto out = Kill("YNNQ");
  EXPECT_TRUE(out.contains(">UNKNOWN<")) << out;
  EXPECT_TRUE(out.contains("#5 @2")) << out;
}

class LogoffMailTest : public MailListTest {};

TEST_F(LogoffMailTest, RemovesDeletedMail) {
  AddMail("first", 2);
  AddRecord(NewMail("to user 2", 2, 3, 0));
  auto outbound = NewMail("to another system", 1, 1, 0);
  outbound.tosys = 2;
  AddRecord(outbound);
  AddMail("last", 2);
  {
    MailList list;
    ASSERT_TRUE(list.Load(1));
    mailrec m{};
    ASSERT_TRUE(list.read(0, m));
    ASSERT_TRUE(list.Delete(0));
  }
  ASSERT_EQ(4u, mail().size());
  a()->user()->email_waiting(5);
  Run("", [] { logoff(); });

  const auto left = mail();
  ASSERT_EQ(3u, left.size());
  EXPECT_STREQ("to user 2", left[0].title);
  EXPECT_STREQ("to another system", left[1].title);
  EXPECT_STREQ("last", left[2].title);
  EXPECT_TRUE(readfile(&left[2].msg, "email").value_or("").contains("Text of last"));
  EXPECT_EQ(1, a()->user()->email_waiting());
}
