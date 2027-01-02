/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2016-2022, WWIV Software Services             */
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
#include "network2/subs.h"

#include "core/datetime.h"
#include "core/fake_clock.h"
#include "core/file.h"
#include "net_core/netdat.h"
#include "network2/context.h"
#include "sdk/filenames.h"
#include "sdk/net/packets.h"
#include "sdk/net/subscribers.h"
#include "sdk/sdk_helper.h"
#include "sdk/subxtr.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "gtest/gtest.h"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::net;
using namespace wwiv::net::network2;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;

namespace {
struct ResponseCase {
  uint8_t code;
  const char* message;
};

const std::vector<ResponseCase> kResponses = {
    {0, "Success! You have been added to or removed from the sub."},
    {1, "That sub is not hosted here."},
    {2, "You were not listed for the sub."},
    {3, "The sub is not under automatic control.  Send email instead."},
    {4, "You are already in the sub."},
    {0xff, "Error Adding or Dropping Sub"},
    {42, "Unknown response code 42"},
};
} // namespace

class Network2SubsResponseTest : public testing::Test {
public:
  Network2SubsResponseTest() : clock_(DateTime::now()) {}

  void SetUp() override {
    UserManager um(helper.config());
    User u{};
    User::CreateNewUserRecord(&u, 50, 20, 0, 0.1234f, {7, 11, 14, 13, 31, 10, 12, 9, 5, 3},
                              {7, 15, 15, 15, 112, 15, 15, 7, 7, 7});
    u.set_name("SYSOP");
    ASSERT_TRUE(um.writeuser(&u, 1));

    nets_.push_back(helper.CreateTestNetwork(network_type_t::wwivnet));
    user_manager_ = std::make_unique<UserManager>(helper.config());
    netdat_ =
        std::make_unique<NetDat>(helper.gfilesdir(), helper.logdir(), nets_.front(), '2', clock_);
    context_ =
        std::make_unique<Context>(helper.config(), nets_.front(), *user_manager_, nets_, *netdat_);
    ClearNetworkDir();
  }

  void ClearNetworkDir() {
    for (const auto& e : std::filesystem::directory_iterator(nets_.front().dir)) {
      std::filesystem::remove_all(e.path());
    }
  }

  // Reads and removes the pending packets, leaving subscriber files in place.
  std::vector<NetPacket> TakePending(const std::string& prefix) {
    std::vector<NetPacket> result;
    std::vector<std::filesystem::path> paths;
    for (const auto& e : std::filesystem::directory_iterator(nets_.front().dir)) {
      if (e.path().filename().string().starts_with(prefix)) {
        paths.push_back(e.path());
      }
    }
    for (const auto& path : paths) {
      {
        File f(path);
        if (f.Open(File::modeReadOnly | File::modeBinary)) {
          for (;;) {
            auto [packet, response] = read_packet(f, false);
            if (response != ReadNetPacketResponse::OK) {
              break;
            }
            result.push_back(packet);
          }
        }
      }
      std::filesystem::remove(path);
    }
    return result;
  }

  static NetPacket Response(bool drop, const std::string& text) {
    net_header_rec nh{};
    nh.tosys = 1;
    nh.touser = 1;
    nh.fromsys = 60;
    nh.fromuser = 1;
    nh.main_type = drop ? main_type_sub_drop_resp : main_type_sub_add_resp;
    nh.daten = 915192000;
    return NetPacket(nh, {}, text);
  }

  static std::string ResponseText(uint8_t code, const std::string& message) {
    std::string text = "IBBSDAT";
    text.push_back('\0');
    text.push_back(static_cast<char>(code));
    text.append("Sub Type IBBSDAT");
    text.push_back('\0');
    text.append("SYSOP #1\r\n12/31/26 05:00:00\r\n\r\n");
    text.append(message);
    return text;
  }

  void ExpectEmail(bool drop, const std::string& expected_message, const std::string& expected_text,
                   const std::string& subtype = "IBBSDAT", uint16_t fromsys = 60) {
    const auto emails = TakePending("p0-2-");
    ASSERT_EQ(1u, emails.size());
    const auto& email = emails.front();
    EXPECT_EQ(main_type_email, email.nh.main_type);
    EXPECT_EQ(1u, email.nh.touser);
    EXPECT_EQ(fromsys, email.nh.fromsys);
    const auto& raw = email.text();
    const auto title_end = raw.find('\0');
    ASSERT_NE(std::string::npos, title_end);
    EXPECT_EQ("WWIV AreaFix (" + nets_.front().name + ") Response for subtype '" + subtype + "'",
              raw.substr(0, title_end));
    const auto body = raw.find("SubType '");
    ASSERT_NE(std::string::npos, body);
    const auto expected = "SubType '" + subtype + "', (" + (drop ? "drop" : "add") +
                          ") Response: '" + expected_message + "'\r\n" + expected_text;
    EXPECT_EQ(expected, raw.substr(body));
  }

  // Sends a request to this system as the host and returns the response it writes.
  void Request(bool drop, const std::string& subtype, std::vector<NetPacket>& result) {
    RawRequest(drop, subtype + std::string(1, '\0'), result);
  }

  // Sends the given request text exactly as it is.
  void RawRequest(bool drop, const std::string& text, std::vector<NetPacket>& result) {
    net_header_rec nh{};
    nh.fromsys = 60;
    nh.fromuser = 1;
    nh.tosys = 1;
    nh.touser = 1;
    nh.main_type = drop ? main_type_sub_drop_req : main_type_sub_add_req;
    NetPacket p(nh, {}, text);
    if (drop) {
      ASSERT_TRUE(handle_sub_drop_req(*context_, p));
    } else {
      ASSERT_TRUE(handle_sub_add_req(*context_, p));
    }
    result = TakePending("p1-2-");
  }

  void ExpectRoundTrip(bool drop, const std::string& subtype, const ResponseCase& expected,
                       const std::string& expected_text) {
    SCOPED_TRACE(testing::Message()
                 << (drop ? "drop" : "add") << " code " << static_cast<int>(expected.code));
    std::vector<NetPacket> sent;
    ASSERT_NO_FATAL_FAILURE(Request(drop, subtype, sent));
    ASSERT_EQ(1u, sent.size());
    auto& p = sent.front();
    EXPECT_EQ(drop ? main_type_sub_drop_resp : main_type_sub_add_resp, p.nh.main_type);
    ASSERT_GE(p.text().size(), subtype.size() + 2);
    EXPECT_EQ(subtype, p.text().substr(0, subtype.size()));
    EXPECT_EQ('\0', p.text()[subtype.size()]);
    EXPECT_EQ(expected.code, static_cast<uint8_t>(p.text()[subtype.size() + 1]));
    ASSERT_TRUE(handle_sub_add_drop_resp(*context_, p, drop ? "drop" : "add"));
    ExpectEmail(drop, expected.message, expected_text, subtype, 1);
  }

  void HostSub() {
    subboard_t s;
    s.name = "IBBS Discussion";
    s.filename = "ibbsdat";
    subboard_network_data_t n;
    n.stype = "IBBSDAT";
    n.net_num = 0;
    n.host = 0;
    n.flags = XTRA_NET_AUTO_ADDDROP;
    s.nets.push_back(n);
    context_->subs.set_subs({s});
  }

  void ExpectRawError(bool drop, const std::string& text) {
    std::vector<NetPacket> sent;
    ASSERT_NO_FATAL_FAILURE(RawRequest(drop, text, sent));
    ASSERT_EQ(1u, sent.size());
    auto& p = sent.front();
    EXPECT_EQ(drop ? main_type_sub_drop_resp : main_type_sub_add_resp, p.nh.main_type);
    ASSERT_GE(p.text().size(), 2u);
    EXPECT_EQ('\0', p.text()[0]);
    EXPECT_EQ(sub_adddrop_error, static_cast<uint8_t>(p.text()[1]));
    ASSERT_TRUE(handle_sub_add_drop_resp(*context_, p, drop ? "drop" : "add"));
    ExpectEmail(drop, "Error Adding or Dropping Sub", "", "", 1);
  }

  SdkHelper helper;
  FakeClock clock_;
  std::vector<Network> nets_;
  std::unique_ptr<UserManager> user_manager_;
  std::unique_ptr<NetDat> netdat_;
  std::unique_ptr<Context> context_;
};

// Every response code, including the zero byte for success, is read correctly,
// and the host's message text is delivered to the sysop.
TEST_F(Network2SubsResponseTest, AllCodesForAddAndDrop) {
  for (const bool drop : {false, true}) {
    for (const auto& c : kResponses) {
      SCOPED_TRACE(testing::Message()
                   << (drop ? "drop" : "add") << " code " << static_cast<int>(c.code));
      const std::string message = "Welcome to the sub.\r\nSecond line.\r\n";
      auto p = Response(drop, ResponseText(c.code, message));
      ASSERT_TRUE(handle_sub_add_drop_resp(*context_, p, drop ? "drop" : "add"));
      ExpectEmail(drop, c.message, message);
    }
  }
}

// A success response with no additional message is still success.
TEST_F(Network2SubsResponseTest, SuccessWithoutMessage) {
  for (const bool drop : {false, true}) {
    auto p = Response(drop, ResponseText(0, ""));
    ASSERT_TRUE(handle_sub_add_drop_resp(*context_, p, drop ? "drop" : "add"));
    ExpectEmail(drop, kResponses.front().message, "");

    const std::string minimal("IBBSDAT\0\0", 9);
    auto q = Response(drop, minimal);
    ASSERT_TRUE(handle_sub_add_drop_resp(*context_, q, drop ? "drop" : "add"));
    ExpectEmail(drop, kResponses.front().message, "");
  }
}

TEST_F(Network2SubsResponseTest, MissingCodeSendsNoEmail) {
  const std::vector<std::string> texts = {"", "IBBSDAT", std::string("IBBSDAT\0", 8)};
  for (const bool drop : {false, true}) {
    for (const auto& text : texts) {
      auto p = Response(drop, text);
      EXPECT_FALSE(handle_sub_add_drop_resp(*context_, p, drop ? "drop" : "add"));
      EXPECT_TRUE(TakePending("p0-2-").empty());
    }
  }
}

// Exercises the packets that this system builds when it answers requests as a host.
TEST_F(Network2SubsResponseTest, RoundTripFromHost) {
  ExpectRoundTrip(false, "IBBSDAT", kResponses[1], "");
  ExpectRoundTrip(true, "IBBSDAT", kResponses[1], "");

  HostSub();
  {
    std::ofstream f(FilePath(nets_.front().dir, "saIBBSDAT.net"), std::ios::binary);
    f << "You were added.\n";
  }
  {
    std::ofstream f(FilePath(nets_.front().dir, "srIBBSDAT.net"), std::ios::binary);
    f << "Your request was refused.\n";
  }

  ExpectRoundTrip(false, "IBBSDAT", kResponses[0], "You were added.\n");
  ExpectRoundTrip(false, "IBBSDAT", kResponses[4], "Your request was refused.\n");
  ExpectRoundTrip(true, "IBBSDAT", kResponses[0], "");
  ExpectRoundTrip(true, "IBBSDAT", kResponses[2], "");

  ASSERT_TRUE(WriteSubcriberFile(FilePath(nets_.front().dir, DISALLOW_NET), {60}));
  ExpectRoundTrip(false, "IBBSDAT", kResponses[3], "Your request was refused.\n");

  {
    std::ofstream f(FilePath(nets_.front().dir, "sr.net"), std::ios::binary);
    f << "Internal error.\n";
  }
  ExpectRoundTrip(false, "", kResponses[5], "Internal error.\n");
  ExpectRoundTrip(true, "", kResponses[5], "");
}

// Listing a sub in subs.lst does not allow other systems to subscribe automatically.
TEST_F(Network2SubsResponseTest, AddWithoutAutoAddDropFlag) {
  {
    std::ofstream f(FilePath(nets_.front().dir, "srIBBSDAT.net"), std::ios::binary);
    f << "Your request was refused.\n";
  }
  const auto subscriber_fn = FilePath(nets_.front().dir, "nIBBSDAT.net");
  ASSERT_TRUE(WriteSubcriberFile(subscriber_fn, {61}));

  for (const int32_t flags : {0, XTRA_NET_AUTO_INFO}) {
    SCOPED_TRACE(flags);
    HostSub();
    auto subs = context_->subs.subs();
    subs.front().nets.front().flags = flags;

    // An automatic entry for the same subtype elsewhere must not enable this one.
    auto other_network = subs.front().nets.front();
    other_network.net_num = 1;
    other_network.flags = XTRA_NET_AUTO_ADDDROP;
    subs.front().nets.push_back(other_network);
    auto remote = other_network;
    remote.net_num = 0;
    remote.host = 61;
    subs.front().nets.push_back(remote);
    context_->subs.set_subs(subs);

    ExpectRoundTrip(false, "IBBSDAT", kResponses[3], "Your request was refused.\n");
    EXPECT_EQ((std::set<uint16_t>{61}), ReadSubcriberFile(subscriber_fn));
  }

  HostSub();
  ExpectRoundTrip(false, "IBBSDAT", kResponses[0], "");
  EXPECT_EQ((std::set<uint16_t>{60, 61}), ReadSubcriberFile(subscriber_fn));
}

TEST_F(Network2SubsResponseTest, DropWithoutAutoAddDropFlag) {
  HostSub();
  auto subs = context_->subs.subs();
  subs.front().nets.front().flags = XTRA_NET_AUTO_INFO;
  context_->subs.set_subs(subs);

  const auto subscriber_fn = FilePath(nets_.front().dir, "nIBBSDAT.net");
  ASSERT_TRUE(WriteSubcriberFile(subscriber_fn, {60, 61}));
  ExpectRoundTrip(true, "IBBSDAT", kResponses[3], "");
  EXPECT_EQ((std::set<uint16_t>{60, 61}), ReadSubcriberFile(subscriber_fn));

  HostSub();
  ExpectRoundTrip(true, "IBBSDAT", kResponses[0], "");
  EXPECT_EQ((std::set<uint16_t>{61}), ReadSubcriberFile(subscriber_fn));
}

// Requests with no subtype and no terminating NUL.
TEST_F(Network2SubsResponseTest, AddEmptySubtypeWithoutNul) {
  HostSub();
  ExpectRawError(false, "");
}

TEST_F(Network2SubsResponseTest, AddWhitespaceSubtypeWithoutNul) {
  HostSub();
  ExpectRawError(false, "\r\n");
}

TEST_F(Network2SubsResponseTest, DropEmptySubtypeWithoutNul) {
  HostSub();
  ExpectRawError(true, "");
}

TEST_F(Network2SubsResponseTest, DropWhitespaceSubtypeWithoutNul) {
  HostSub();
  ExpectRawError(true, "\r\n");
}
