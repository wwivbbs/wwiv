/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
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
/**************************************************************************/
#include "network2/email.h"

#include "gtest/gtest.h"
#include "core/datafile.h"
#include "core/datetime.h"
#include "core/fake_clock.h"
#include "core/file.h"
#include "net_core/netdat.h"
#include "network2/context.h"
#include "sdk/filenames.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "sdk/msgapi/message_api_wwiv.h"
#include "sdk/net/packets.h"
#include "sdk/sdk_helper.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::net;
using namespace wwiv::net::network2;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::sdk::net;

namespace {
// The system that sends us email.
constexpr uint16_t kSender = 5;
// The local user who receives it.
constexpr uint16_t kRecipient = 2;
} // namespace

class Network2EmailTest : public testing::Test {
public:
  Network2EmailTest() : clock_(DateTime::now()) {}

  void SetUp() override {
    UserManager um(helper.config());
    User u{};
    User::CreateNewUserRecord(&u, 50, 20, 0, 0.1234f, {7, 11, 14, 13, 31, 10, 12, 9, 5, 3},
                              {7, 15, 15, 15, 112, 15, 15, 7, 7, 7});
    u.set_name("SYSOP");
    ASSERT_TRUE(um.writeuser(&u, 1));
    u.set_name("FRANK");
    ASSERT_TRUE(um.writeuser(&u, kRecipient));

    nets_.push_back(helper.CreateTestNetwork(network_type_t::wwivnet));
    user_manager_ = std::make_unique<UserManager>(helper.config());
    netdat_ = std::make_unique<NetDat>(helper.gfilesdir(), helper.logdir(), nets_.front(), '2',
                                       clock_);
    context_ = std::make_unique<Context>(helper.config(), nets_.front(), *user_manager_, nets_,
                                         *netdat_);
    MessageApiOptions options;
    options.overflow_strategy = OverflowStrategy::delete_none;
    auto api = std::make_unique<WWIVMessageApi>(options, helper.config(), nets_,
                                                new NullLastReadImpl());
    context_->set_email_api(std::move(api));
  }

  // Email to a user number, from kSender.
  static NetPacket Email(uint16_t to_user, const std::string& sender) {
    const std::string text =
        std::string("Test Title") + '\0' + sender + "\r\n12/20/26 10:00:00\r\nHello\r\n";
    net_header_rec nh{};
    nh.tosys = 1;
    nh.touser = to_user;
    nh.fromsys = kSender;
    nh.fromuser = 1;
    nh.main_type = main_type_email;
    nh.daten = 915192000;
    return NetPacket(nh, {}, text);
  }

  // Email by name, from kSender.
  static NetPacket EmailByName(const std::string& to_name, const std::string& sender) {
    const std::string text = to_name + '\0' + "Test Title" + '\0' + sender +
                             "\r\n12/20/26 10:00:00\r\nHello\r\n";
    net_header_rec nh{};
    nh.tosys = 1;
    nh.touser = 0;
    nh.fromsys = kSender;
    nh.fromuser = 1;
    nh.main_type = main_type_email_name;
    nh.daten = 915192000;
    return NetPacket(nh, {}, text);
  }

  // The short messages in smw.dat.
  [[nodiscard]] std::vector<shortmsgrec> ssms() const {
    std::vector<shortmsgrec> result;
    const auto path = FilePath(helper.datadir(), SMW_DAT);
    if (!File::Exists(path)) {
      return result;
    }
    DataFile<shortmsgrec> file(path, File::modeReadOnly | File::modeBinary);
    if (file) {
      file.ReadVector(result);
    }
    return result;
  }

  [[nodiscard]] User user(int n) const {
    User u;
    user_manager_->readuser(&u, n);
    return u;
  }

  [[nodiscard]] int deadnet() const {
    auto count = 0;
    for (const auto& e : std::filesystem::directory_iterator(nets_.front().dir)) {
      if (!e.path().filename().string().starts_with(DEAD_NET)) {
        continue;
      }
      File f(e.path());
      if (!f.Open(File::modeReadOnly | File::modeBinary)) {
        continue;
      }
      for (;;) {
        auto [packet, response] = read_packet(f, false);
        if (response != ReadNetPacketResponse::OK) {
          break;
        }
        ++count;
      }
    }
    return count;
  }


  // Marks an instance as online with the given user.
  void SetInstance(int node, int user_number, bool online) {
    Instances instances(helper.config());
    instancerec ir{};
    ir.number = static_cast<int16_t>(node);
    ir.user = static_cast<int16_t>(user_number);
    ir.flags = online ? INST_FLAGS_ONLINE : 0;
    ASSERT_TRUE(instances.upsert(node, ir));
  }

  // The live inter-instance messages waiting for an instance.
  [[nodiscard]] std::vector<instance_message_t> instmsgs(int node) const {
    return read_all_instance_messages(helper.config(), node);
  }

  // The scratch directory of an instance.
  [[nodiscard]] std::filesystem::path scratch(int node) const {
    return helper.root_directory() / "e" / "scratch" / std::to_string(node);
  }

  SdkHelper helper;
  FakeClock clock_;
  std::vector<Network> nets_;
  std::unique_ptr<UserManager> user_manager_;
  std::unique_ptr<NetDat> netdat_;
  std::unique_ptr<Context> context_;
};

// Email to a user number sends the recipient a short message naming the sender,
// and both the email waiting count and the short message flag are kept.
TEST_F(Network2EmailTest, Email_SendsShortMessage) {
  auto p = Email(kRecipient, "JOE #1 @5");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  const auto s = ssms();
  ASSERT_EQ(1u, s.size());
  EXPECT_EQ(0, s.front().tosys);
  EXPECT_EQ(kRecipient, s.front().touser);
  EXPECT_STREQ("JOE #1 @5 sent you email.", s.front().message);
  const auto u = user(kRecipient);
  EXPECT_EQ(1, u.email_waiting());
  EXPECT_TRUE(u.ssm());
}

// Email by name, such as FTN NetMail, does the same, and the sender keeps its
// FTN address.
TEST_F(Network2EmailTest, EmailByName_SendsShortMessage) {
  auto p = EmailByName("Frank", "FileFix (1:229/426)");
  ASSERT_TRUE(handle_email_byname(*context_, p));

  const auto s = ssms();
  ASSERT_EQ(1u, s.size());
  EXPECT_EQ(kRecipient, s.front().touser);
  EXPECT_STREQ("FileFix (1:229/426) sent you email.", s.front().message);
  EXPECT_EQ(1, user(kRecipient).email_waiting());
}

// Color codes and stray whitespace in the sender name are removed.
TEST_F(Network2EmailTest, Email_SenderColorCodesRemoved) {
  auto p = Email(kRecipient, "  |#1JOE |#2Smith  ");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  const auto s = ssms();
  ASSERT_EQ(1u, s.size());
  EXPECT_STREQ("JOE Smith sent you email.", s.front().message);
}

// WWIV pipe codes that stripcolors() leaves behind, such as macros, cursor
// movement, and pipe expressions, are removed from the sender name so they
// cannot run when the notification is displayed.
TEST_F(Network2EmailTest, Email_SenderPipeCodesRemoved) {
  auto p = Email(kRecipient, "JOE|@! |[JSmith|{user}|");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  const auto s = ssms();
  ASSERT_EQ(1u, s.size());
  EXPECT_STREQ("JOE@! [JSmith{user} sent you email.", s.front().message);
}

// The same pipe codes are removed from the live message sent when the
// recipient is online.
TEST_F(Network2EmailTest, Email_Online_SenderPipeCodesRemoved) {
  SetInstance(1, kRecipient, true);
  auto p = Email(kRecipient, "|@!|[2J");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  const auto m = instmsgs(1);
  ASSERT_EQ(1u, m.size());
  EXPECT_EQ("@![2J sent you email.", m.front().message);
  EXPECT_TRUE(ssms().empty());
}

// Without a sender name, the short message uses the generic local email text.
TEST_F(Network2EmailTest, Email_NoSender) {
  auto p = Email(kRecipient, "   ");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  const auto s = ssms();
  ASSERT_EQ(1u, s.size());
  EXPECT_STREQ("You just received email.", s.front().message);
}

// A very long sender name is shortened so the short message fits in 80 characters.
TEST_F(Network2EmailTest, Email_LongSenderFits) {
  auto p = Email(kRecipient, std::string(120, 'X'));
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  const auto s = ssms();
  ASSERT_EQ(1u, s.size());
  const std::string m(s.front().message);
  EXPECT_EQ(80u, m.size());
  EXPECT_TRUE(m.ends_with(" sent you email."));
}

// Email to a user number that does not exist is discarded without a short message.
TEST_F(Network2EmailTest, Email_MissingUser_NoShortMessage) {
  auto p = Email(40, "JOE");
  EXPECT_FALSE(handle_email(*context_, 40, p));
  EXPECT_TRUE(ssms().empty());
}

// Email to a deleted user is discarded without a short message.
TEST_F(Network2EmailTest, Email_DeletedUser_NoShortMessage) {
  {
    User u = user(kRecipient);
    u.set_inact(User::userDeleted);
    ASSERT_TRUE(user_manager_->writeuser(&u, kRecipient));
  }
  auto p = Email(kRecipient, "JOE");
  EXPECT_FALSE(handle_email(*context_, kRecipient, p));
  EXPECT_TRUE(ssms().empty());
}

// Email by name to nobody here goes to dead.net without a short message.
TEST_F(Network2EmailTest, EmailByName_UnknownName_NoShortMessage) {
  auto p = EmailByName("Nobody", "JOE");
  handle_email_byname(*context_, p);
  EXPECT_EQ(1, deadnet());
  EXPECT_TRUE(ssms().empty());
}

// Email that cannot be saved goes to dead.net without a short message.
TEST_F(Network2EmailTest, Email_AddMessageFails_NoShortMessage) {
  // Put a directory where the email message file goes, so it cannot be written.
  const auto msgs = helper.msgsdir();
  std::filesystem::remove(FilePath(msgs, EMAIL_DAT));
  ASSERT_TRUE(std::filesystem::create_directory(FilePath(msgs, EMAIL_DAT)));

  auto p = Email(kRecipient, "JOE");
  handle_email(*context_, kRecipient, p);
  EXPECT_EQ(1, deadnet());
  EXPECT_TRUE(ssms().empty());
  EXPECT_EQ(0, user(kRecipient).email_waiting());
}

// Email for a user who is online is announced live on that instance, and no
// short message is left for the next logon.
TEST_F(Network2EmailTest, Email_Online_SendsInstanceMessage) {
  SetInstance(1, kRecipient, true);
  auto p = Email(kRecipient, "JOE #1 @5");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  const auto m = instmsgs(1);
  ASSERT_EQ(1u, m.size());
  EXPECT_EQ(instance_message_type_t::system, m.front().message_type);
  EXPECT_EQ("JOE #1 @5 sent you email.", m.front().message);
  EXPECT_TRUE(ssms().empty());
  const auto u = user(kRecipient);
  EXPECT_EQ(1, u.email_waiting());
  EXPECT_FALSE(u.ssm());
}

// NetMail by name for a user who is online is announced live too.
TEST_F(Network2EmailTest, EmailByName_Online_SendsInstanceMessage) {
  SetInstance(1, kRecipient, true);
  auto p = EmailByName("Frank", "FileFix (1:229/426)");
  ASSERT_TRUE(handle_email_byname(*context_, p));

  const auto m = instmsgs(1);
  ASSERT_EQ(1u, m.size());
  EXPECT_EQ("FileFix (1:229/426) sent you email.", m.front().message);
  EXPECT_TRUE(ssms().empty());
}

// A user online on more than one instance is announced on each of them, and
// other users' instances get nothing.
TEST_F(Network2EmailTest, Email_OnlineOnSeveralInstances) {
  SetInstance(1, kRecipient, true);
  SetInstance(2, 1, true);
  SetInstance(3, kRecipient, true);
  SetInstance(4, kRecipient, false);
  auto p = Email(kRecipient, "JOE");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  EXPECT_EQ(1u, instmsgs(1).size());
  EXPECT_TRUE(instmsgs(2).empty());
  EXPECT_EQ(1u, instmsgs(3).size());
  EXPECT_TRUE(instmsgs(4).empty());
  EXPECT_TRUE(ssms().empty());
}

// An instance where another user is online does not count as the recipient
// being online, so a short message is left.
TEST_F(Network2EmailTest, Email_OtherUserOnline_SendsShortMessage) {
  SetInstance(1, 1, true);
  auto p = Email(kRecipient, "JOE");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  EXPECT_TRUE(instmsgs(1).empty());
  EXPECT_EQ(1u, ssms().size());
}

// If the live message cannot be delivered to any online instance, a short
// message is left instead.
TEST_F(Network2EmailTest, Email_Online_InstanceMessageFails_SendsShortMessage) {
  SetInstance(1, kRecipient, true);
  // Without its scratch directory, the instance cannot receive messages.
  std::filesystem::remove_all(scratch(1));
  auto p = Email(kRecipient, "JOE");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  const auto s = ssms();
  ASSERT_EQ(1u, s.size());
  EXPECT_STREQ("JOE sent you email.", s.front().message);
}

// If one of two online instances cannot be delivered to, the other still gets
// the live message, and no short message is left.
TEST_F(Network2EmailTest, Email_Online_OneInstanceFails) {
  SetInstance(1, kRecipient, true);
  SetInstance(2, kRecipient, true);
  std::filesystem::remove_all(scratch(1));
  auto p = Email(kRecipient, "JOE");
  ASSERT_TRUE(handle_email(*context_, kRecipient, p));

  EXPECT_EQ(1u, instmsgs(2).size());
  EXPECT_TRUE(ssms().empty());
}

// Each email raises the waiting count by one.
TEST_F(Network2EmailTest, Email_WaitingCount) {
  for (const auto expected : {1, 2}) {
    auto p = Email(kRecipient, "JOE");
    ASSERT_TRUE(handle_email(*context_, kRecipient, p));
    EXPECT_EQ(expected, user(kRecipient).email_waiting());
  }
}
