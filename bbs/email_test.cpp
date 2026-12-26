/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*              Copyright (C)2014-2022, WWIV Software Services            */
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
#include "gtest/gtest.h"

#include "bbs/email.h"

#include "bbs/bbs.h"
#include "bbs/bbs_helper.h"
#include "bbs/inmsg.h"
#include "bbs/message_file.h"
#include "bbs/qwk/qwk_email.h"
#include "common/common_helper.h"
#include "common/workspace.h"
#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/names.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"
#include "sdk/net/legacy_net.h"
#include "sdk/net/networks.h"
#include "sdk/net/packets.h"
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::strings;

TEST(EmailTest, Smoke) {
  EXPECT_EQ("1", fixup_user_entered_email("1"));
  EXPECT_EQ("1@1", fixup_user_entered_email("1@1"));
  EXPECT_EQ("1@1.WWIVNET", fixup_user_entered_email("1@1.WWIVNET"));

  EXPECT_EQ("rushfan@wwiv.us @32767", fixup_user_entered_email("rushfan@wwiv.us @32767"));
  EXPECT_EQ("rushfan@wwiv.us @32767", fixup_user_entered_email("rushfan@wwiv.us"));
  EXPECT_EQ("rushfan (1:1/100) @32765", fixup_user_entered_email("rushfan (1:1/100)"));
  EXPECT_EQ("rushfan (1:1/100) @32765", fixup_user_entered_email("rushfan (1:1/100) @32765"));
}

class DelMailTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    ASSERT_TRUE(helper.files().Mkdir("msgs"));
    a()->init_status_and_instances_for_test();
    a()->init_users_for_test();
  }

  static mailrec NewMail(uint16_t to, const messagerec& msg) {
    mailrec m{};
    m.touser = to;
    m.fromuser = 1;
    m.daten = 915192000;
    m.msg = msg;
    return m;
  }

  BbsHelper helper;
};

// Carbon copies share the text, without status_multimail to say so. Deleting one of them
// used to free the text of the others.
TEST_F(DelMailTest, SharedText_FreedWithTheLastMail) {
  messagerec msg{};
  msg.storage_type = EMAIL_STORAGE;
  ASSERT_TRUE(savefile("Hello\r\n\x1a", &msg, "email"));

  auto file = OpenEmailFile(true);
  ASSERT_TRUE(file->IsOpen());
  for (const uint16_t to : {2, 3}) {
    const auto m = NewMail(to, msg);
    file->Write(&m, sizeof(mailrec));
  }

  // A freed block can still be read until it's used again, so check what the next message
  // saved uses.
  delmail(*file, 0);
  messagerec next{};
  next.storage_type = EMAIL_STORAGE;
  ASSERT_TRUE(savefile("Next\r\n\x1a", &next, "email"));
  EXPECT_NE(msg.stored_as, next.stored_as);
  EXPECT_TRUE(readfile(&msg, "email").value_or("").starts_with("Hello\r\n"));

  delmail(*file, 1);
  ASSERT_TRUE(savefile("Last\r\n\x1a", &next, "email"));
  EXPECT_EQ(msg.stored_as, next.stored_as);
}

// Sends mail as a caller does. The text of mail to a network is copied to the packet, so
// nothing uses the copy in msgs/email.dat once it's sent (#1908).
class SendEmailTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    ASSERT_TRUE(helper.files().Mkdir("msgs"));
    ASSERT_TRUE(helper.files().Mkdir("temp"));
    helper.sess().dirs().temp_directory(helper.files().DirName("temp"));
    // Set these first, because UserManager copies them.
    helper.config().max_users(10);
    helper.config().raw_config().userreclen = sizeof(userrec);
    a()->init_status_and_instances_for_test();
    a()->init_users_for_test();
    // This reads the networks too, so add ours after it.
    a()->init_message_areas_for_test();
    a()->users()->set_user_writes_allowed(true);
    for (const auto user_number : {1, 2}) {
      User user;
      user.set_name(StrCat("USER", user_number));
      a()->users()->writeuser(&user, user_number);
      a()->names()->Add(user.name(), user_number);
    }
    a()->sess().user_num(1);
    a()->sess().effective_sl(10);
    // Don't ask about attaching a file.
    a()->config()->validated_sl(20);
    SetEmailsPerDay(20);
    a()->config()->max_waiting(20);

    // This BBS is @1, and can reach @2.
    const auto dir = helper.files().CreateTempFilePath("net/x").parent_path();
    std::filesystem::create_directories(dir);
    const std::filesystem::path dir_with_slash = StrCat(dir.string(), File::pathSeparatorChar);
    ASSERT_TRUE(
        a()->nets().insert(0, Network(network_type_t::wwivnet, "NetA", dir_with_slash, 1)));
    a()->set_net_num(0);
    net_system_list_rec system{};
    system.sysnum = 2;
    system.numhops = 1;
    DataFile<net_system_list_rec> file(FilePath(dir, BBSDATA_NET), File::modeBinary |
                                                                       File::modeCreateFile |
                                                                       File::modeReadWrite);
    ASSERT_TRUE(file);
    ASSERT_TRUE(file.Write(0, &system));
  }

  static void SetEmailsPerDay(uint16_t emails) {
    auto sl = a()->config()->sl(10);
    sl.emails = emails;
    a()->config()->sl(10, sl);
  }

  static void AddAbility(uint32_t ability) {
    auto sl = a()->config()->sl(10);
    sl.ability |= ability;
    a()->config()->sl(10, sl);
  }

  void QwkReply(const std::string& address) {
    char title[] = "Hello";
    char to[81]{};
    to_char_array(to, address);
    helper.io()->push_local_keys("Y");
    wwiv::bbs::qwk::qwk_email_text("Body", title, to);
  }

  // Writes "Body" to a user, answering the prompts with keys.
  void Email(uint16_t user_number, uint16_t system_number, const std::string& keys = "",
             int anony = 0) {
    {
      TextFile file(FilePath(a()->sess().dirs().temp_directory(), INPUT_MSG), "wt");
      file.WriteLine("Body");
    }
    wwiv::common::use_workspace = true;
    helper.io()->push_local_keys(keys);
    email("Hello", user_number, system_number, true, anony);
  }

  // Makes the network's outbound packet file impossible to open.
  static void BreakPacketFile() { std::filesystem::create_directories(PacketPath()); }

  static std::filesystem::path PacketPath() {
    return FilePath(a()->nets()[0].dir, StrCat("p0", a()->network_extension()));
  }

  static std::vector<NetPacket> packets() {
    std::vector<NetPacket> result;
    File f(PacketPath());
    if (!f.Open(File::modeReadOnly | File::modeBinary)) {
      return result;
    }
    for (;;) {
      auto [packet, response] = read_packet(f, false);
      if (response != ReadNetPacketResponse::OK) {
        break;
      }
      result.push_back(packet);
    }
    return result;
  }

  static std::vector<mailrec> local_mail() {
    DataFile<mailrec> file(FilePath(a()->config()->datadir(), EMAIL_DAT));
    std::vector<mailrec> result;
    if (file) {
      file.ReadVector(result);
    }
    return result;
  }

  // True if msgs/email.dat has no text in it: the next message gets the first block.
  static bool text_file_is_empty() {
    messagerec next{};
    next.storage_type = EMAIL_STORAGE;
    EXPECT_TRUE(savefile("Next\r\n", &next, "email"));
    return next.stored_as == 1;
  }

  BbsHelper helper;
};

TEST_F(SendEmailTest, Local_KeepsText) {
  Email(2, 0);
  const auto mail = local_mail();
  ASSERT_EQ(1u, mail.size());
  EXPECT_FALSE(text_file_is_empty());
  EXPECT_TRUE(readfile(&mail[0].msg, "email").value_or("").contains("Body"));
}

TEST_F(SendEmailTest, Network_FreesText) {
  Email(1, 2);
  const auto sent = packets();
  ASSERT_EQ(1u, sent.size());
  EXPECT_TRUE(sent[0].text().contains("Body"));
  EXPECT_TRUE(text_file_is_empty());
}

TEST_F(SendEmailTest, Network_SendFails_FreesText) {
  BreakPacketFile();
  Email(1, 2);
  EXPECT_TRUE(text_file_is_empty());
}

TEST_F(SendEmailTest, CarbonCopy_AllNetwork_FreesText) {
  a()->SetCarbonCopyEnabled(true);
  Email(1, 2, "Y2@2.NetA\r\rN");
  const auto sent = packets();
  ASSERT_EQ(2u, sent.size());
  EXPECT_EQ(1, sent[0].nh.touser);
  EXPECT_EQ(2, sent[1].nh.touser);
  for (const auto& p : sent) {
    EXPECT_TRUE(p.text().contains("Body"));
  }
  EXPECT_TRUE(text_file_is_empty());
}

// The local copy uses the text, whether it's sent before or after the network one.
TEST_F(SendEmailTest, CarbonCopy_LocalAndNetwork_KeepsText) {
  a()->SetCarbonCopyEnabled(true);
  Email(2, 0, "Y1@2.NetA\r\rN");
  Email(1, 2, "Y2\r\rN");
  EXPECT_EQ(2u, packets().size());
  const auto mail = local_mail();
  ASSERT_EQ(2u, mail.size());
  EXPECT_FALSE(text_file_is_empty());
  for (const auto& m : mail) {
    EXPECT_TRUE(readfile(&m.msg, "email").value_or("").contains("Body"));
  }
}

TEST_F(SendEmailTest, QwkReply) {
  char title[] = "Hello";
  char to_network[81] = "1@2.NetA";
  helper.io()->push_local_keys("Y");
  wwiv::bbs::qwk::qwk_email_text("Body", title, to_network);
  const auto sent = packets();
  ASSERT_EQ(1u, sent.size());
  EXPECT_TRUE(sent[0].text().contains("Body"));
  EXPECT_TRUE(text_file_is_empty());

  char to_local[81] = "2";
  helper.io()->push_local_keys("Y");
  wwiv::bbs::qwk::qwk_email_text("Body", title, to_local);
  const auto mail = local_mail();
  ASSERT_EQ(1u, mail.size());
  EXPECT_TRUE(readfile(&mail[0].msg, "email").value_or("").contains("Body"));
}

// Carbon copies have the same limits as the first recipient. The last N is only read if a copy is
// wrongly accepted, so that the test fails instead of waiting for a key.
TEST_F(SendEmailTest, CarbonCopy_RestrictNet_NotSent) {
  a()->SetCarbonCopyEnabled(true);
  a()->user()->set_restrict(User::restrictNet);
  Email(2, 0, "Y1@2.NetA\r\rN");
  EXPECT_TRUE(packets().empty());
  EXPECT_EQ(1u, local_mail().size());
}

TEST_F(SendEmailTest, CarbonCopy_RestrictEmail_NotSent) {
  a()->SetCarbonCopyEnabled(true);
  a()->user()->set_restrict(User::restrictEmail);
  // The first mail is forced, but the copy isn't.
  Email(1, 0, "Y2\r\rN");
  const auto mail = local_mail();
  ASSERT_EQ(1u, mail.size());
  EXPECT_EQ(1, mail[0].touser);
}

// The copies are sent together, so each one has to count those entered before it.
TEST_F(SendEmailTest, CarbonCopy_DailyLimit) {
  a()->SetCarbonCopyEnabled(true);
  SetEmailsPerDay(2);
  Email(2, 0, "Y1@2.NetA\r2@2.NetA\r\rN");
  EXPECT_EQ(1u, local_mail().size());
  const auto sent = packets();
  ASSERT_EQ(1u, sent.size());
  EXPECT_EQ(1, sent[0].nh.touser);
}

TEST_F(SendEmailTest, CarbonCopy_MailboxClosed_NotSent) {
  a()->SetCarbonCopyEnabled(true);
  User user;
  ASSERT_TRUE(a()->users()->readuser(&user, 2));
  user.close_mailbox();
  a()->users()->writeuser(&user, 2);
  Email(1, 2, "Y2\r\rN");
  EXPECT_TRUE(local_mail().empty());
  EXPECT_EQ(1u, packets().size());
}

TEST_F(SendEmailTest, CarbonCopy_Forwarded) {
  a()->SetCarbonCopyEnabled(true);
  User user;
  ASSERT_TRUE(a()->users()->readuser(&user, 2));
  user.forward_usernum(1);
  a()->users()->writeuser(&user, 2);
  Email(1, 2, "Y2\r\rN");
  const auto mail = local_mail();
  ASSERT_EQ(1u, mail.size());
  EXPECT_EQ(1, mail[0].touser);
}

TEST_F(SendEmailTest, CarbonCopy_ShowRecipients) {
  a()->SetCarbonCopyEnabled(true);
  Email(2, 0, "Y1@2.NetA\r1\r\rY");
  const auto mail = local_mail();
  ASSERT_EQ(2u, mail.size());
  EXPECT_EQ(mail[0].msg.stored_as, mail[1].msg.stored_as);
  const auto text = readfile(&mail[0].msg, "email").value_or("");
  EXPECT_TRUE(text.ends_with("Body\r\n"
                             "\0037----\r\n"
                             "\0036Original To: \0031User2 #2\r\n"
                             "\0036Carbon Copy: \0031#1@2, User1 #1  \r\n"))
      << text;
}

// The author of an anonymous post or mail stays unknown to someone who writes to them.
TEST_F(SendEmailTest, CarbonCopy_ShowRecipients_AnonymousRecipient) {
  a()->SetCarbonCopyEnabled(true);
  for (const auto anony : {anony_sender, anony_sender_da, anony_sender_pp}) {
    Email(2, 0, "Y1\r\rY", anony);
  }
  const auto mail = local_mail();
  ASSERT_EQ(6u, mail.size());
  for (const auto& m : mail) {
    const auto text = readfile(&m.msg, "email").value_or("");
    EXPECT_TRUE(text.ends_with("\0036Original To: \0031>UNKNOWN<\r\n"
                               "\0036Carbon Copy: \0031User1 #1  \r\n"))
        << text;
  }
}

TEST_F(SendEmailTest, CarbonCopy_ShowRecipients_AnonymousRecipient_CanReadAnonymous) {
  a()->SetCarbonCopyEnabled(true);
  AddAbility(ability_read_email_anony);
  Email(2, 0, "Y1\r\rY", anony_sender);
  const auto mail = local_mail();
  ASSERT_EQ(2u, mail.size());
  EXPECT_TRUE(readfile(&mail[0].msg, "email").value_or("").contains("User2 #2"));
}

// A packet always says who sent it, so an anonymous mail only goes to local users.
TEST_F(SendEmailTest, CarbonCopy_Anonymous_NetworkNotSent) {
  a()->SetCarbonCopyEnabled(true);
  AddAbility(ability_email_anony);
  // The first Y is for "Anonymous?".
  Email(2, 0, "YY1@2.NetA\r1\r\rN");
  EXPECT_TRUE(packets().empty());
  const auto mail = local_mail();
  ASSERT_EQ(2u, mail.size());
  for (const auto& m : mail) {
    EXPECT_EQ(anony_sender, m.anony);
  }
}

TEST_F(SendEmailTest, CarbonCopy_NotAnonymous_NetworkSent) {
  a()->SetCarbonCopyEnabled(true);
  AddAbility(ability_email_anony);
  Email(2, 0, "NY1@2.NetA\r\rN");
  EXPECT_EQ(1u, packets().size());
}

// A local user can forward their mail to a network.
TEST_F(SendEmailTest, CarbonCopy_Anonymous_ForwardedToNetwork_NotSent) {
  a()->SetCarbonCopyEnabled(true);
  AddAbility(ability_email_anony);
  User user;
  ASSERT_TRUE(a()->users()->readuser(&user, 1));
  user.forward_usernum(1);
  user.forward_systemnum(2);
  user.forward_netnum(0);
  a()->users()->writeuser(&user, 1);
  Email(2, 0, "YY1\r\rN");
  EXPECT_TRUE(packets().empty());
  EXPECT_EQ(1u, local_mail().size());
}

// Another node can take the files after they were seen to be free. A read-only file can't be opened
// either, and this keeps it that way for longer than one File::Open tries.
TEST_F(SendEmailTest, OpenEmailApi_TriesAgain) {
  ASSERT_TRUE(OpenEmailApi());
  const auto text_fn = FilePath(a()->config()->msgsdir(), EMAIL_DAT);
  constexpr auto write = std::filesystem::perms::owner_write;
  std::filesystem::permissions(text_fn, write, std::filesystem::perm_options::remove);
  if (File(text_fn).Open(File::modeReadWrite | File::modeBinary)) {
    GTEST_SKIP() << "This user can write to read-only files.";
  }
  std::jthread other_node([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    std::filesystem::permissions(text_fn, write, std::filesystem::perm_options::add);
  });
  const auto mail = OpenEmailApi(std::chrono::seconds(1));
  ASSERT_TRUE(mail);
  EXPECT_TRUE(mail->AddRecord(mailrec{}));
}

// It would take 36 seconds if this waited.
TEST_F(SendEmailTest, OpenEmailApi_CantEverOpen_DoesNotWait) {
  std::filesystem::create_directories(FilePath(a()->config()->msgsdir(), EMAIL_DAT));
  const auto start = std::chrono::steady_clock::now();
  EXPECT_FALSE(OpenEmailApi());
  EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(9));
}

// Wraps like WWIV 4.30 did. This never ended once a line was full.
TEST_F(SendEmailTest, CarbonCopy_ShowRecipients_Wraps) {
  a()->SetCarbonCopyEnabled(true);
  std::string keys = "Y";
  for (auto i = 10001; i <= 10014; i++) {
    keys += StrCat(i, "@2.NetA\r");
  }
  Email(2, 0, StrCat(keys, "\rY"));
  const auto mail = local_mail();
  ASSERT_EQ(1u, mail.size());
  const auto text = readfile(&mail[0].msg, "email").value_or("");
  EXPECT_TRUE(text.ends_with(
      "\0036Original To: \0031User2 #2\r\n"
      "\0036Carbon Copy: \0031#10001@2, #10002@2, #10003@2, #10004@2, #10005@2, #10006@2, \r\n"
      "\0031             #10007@2, #10008@2, #10009@2, #10010@2, #10011@2, #10012@2, \r\n"
      "\0031             #10013@2, #10014@2  \r\n"))
      << text;
}

// Entering an address changes the current network, which must not redirect the first mail.
TEST_F(SendEmailTest, CarbonCopy_Refused_FirstMailKeepsItsNetwork) {
  a()->SetCarbonCopyEnabled(true);
  const auto dir = helper.files().CreateTempFilePath("netb/x").parent_path();
  std::filesystem::create_directories(dir);
  std::filesystem::copy_file(FilePath(a()->nets()[0].dir, BBSDATA_NET),
                             FilePath(dir, BBSDATA_NET));
  const std::filesystem::path dir_with_slash = StrCat(dir.string(), File::pathSeparatorChar);
  ASSERT_TRUE(a()->nets().insert(1, Network(network_type_t::wwivnet, "NetB", dir_with_slash, 1)));
  SetEmailsPerDay(1);
  Email(1, 2, "Y2@2.NetB\r\rN");
  const auto sent = packets();
  ASSERT_EQ(1u, sent.size());
  EXPECT_EQ(1, sent[0].nh.touser);
  EXPECT_FALSE(File::Exists(FilePath(dir, StrCat("p0", a()->network_extension()))));
}

TEST_F(SendEmailTest, QwkReply_RestrictNet_NotSent) {
  a()->user()->set_restrict(User::restrictNet);
  QwkReply("1@2.NetA");
  EXPECT_TRUE(packets().empty());
  EXPECT_TRUE(text_file_is_empty());
}

TEST_F(SendEmailTest, QwkReply_RestrictEmail_NotSent) {
  a()->user()->set_restrict(User::restrictEmail);
  QwkReply("2");
  EXPECT_TRUE(local_mail().empty());
  EXPECT_TRUE(text_file_is_empty());
}

TEST_F(SendEmailTest, QwkReply_DailyLimit_NotSent) {
  SetEmailsPerDay(1);
  a()->user()->email_today(1);
  QwkReply("2");
  EXPECT_TRUE(local_mail().empty());
}
