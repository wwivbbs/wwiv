/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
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
/*                                                                        */
/**************************************************************************/
#include "gtest/gtest.h"

#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/message_api_wwiv.h"
#include "sdk/msgapi/msgapi.h"
#include "sdk/net/packets.h"
#include "sdk/net/subscribers.h"
#include "sdk/sdk_helper.h"
#include "sdk/status.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace std;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::strings;

class MsgApiTest : public testing::Test {
public:
  void SetUp() override {
    MessageApiOptions options;
    options.overflow_strategy = OverflowStrategy::delete_none;
    api.reset(new WWIVMessageApi(options, helper.config(), {}, new NullLastReadImpl()));
  }

  static Message CreateMessage(MessageArea& area, uint16_t from, const string& fromname,
                               const string& title, const string& text) {
    auto msg = area.CreateMessage();

    auto& h = msg.header();
    static uint32_t daten = 915192000;

    h.set_from_system(0);
    h.set_from_usernum(static_cast<uint16_t>(from));
    h.set_title(title);
    h.set_from(fromname);
    h.set_to("To");
    h.set_daten(daten++);
    h.set_in_reply_to("IRT");
    msg.set_text(text);

    return msg;
  }

  SdkHelper helper;
  unique_ptr<MessageApi> api;
};

TEST_F(MsgApiTest, CreateArea) {
  subboard_t sub{};
  sub.filename = "a1";
  ASSERT_TRUE(api->Create(sub, -1));
  auto a1(api->Open(sub, -1));
  EXPECT_TRUE(a1->Close());

  EXPECT_TRUE(File::Exists(FilePath(helper.datadir(), "a1.sub")));
  EXPECT_TRUE(File::Exists(FilePath(helper.msgsdir(), "a1.dat")));
}

TEST_F(MsgApiTest, SmokeTest) {
  subboard_t sub{};
  sub.filename = "a1";
  {
    ASSERT_TRUE(api->Create(sub, -1));
    auto area(api->Open(sub, -1));
    auto msg(CreateMessage(*area, 1234, "From", "Title", "Line1\r\nLine2\r\n"));
    EXPECT_TRUE(area->AddMessage(msg, {}));
  }

  auto a2(api->Open(sub, -1));
  EXPECT_EQ(1, a2->number_of_messages());
  const auto m1 = a2->ReadMessage(1);
  EXPECT_EQ("From", m1->header().from());
}

TEST_F(MsgApiTest, ToName) {
  subboard_t sub{};
  sub.filename = "a1";
  {
    ASSERT_TRUE(api->Create(sub, -1));
    auto area(api->Open(sub, -1));
    auto msg(CreateMessage(*area, 1234, "From", "Title", "Line1\r\nLine2\r\n"));
    msg.header().set_to("Dude");
    EXPECT_TRUE(area->AddMessage(msg, {}));
  }

  auto a2(api->Open(sub, -1));
  const auto m1 = a2->ReadMessage(1);
  EXPECT_EQ("Dude", m1->header().to()) << "T:" << m1->text().string();
}

// AddMessage keeps the post's anonymous flags.
TEST_F(MsgApiTest, AddMessage_KeepsAnonymous) {
  subboard_t sub{};
  sub.filename = "a1";
  {
    ASSERT_TRUE(api->Create(sub, -1));
    auto area(api->Open(sub, -1));
    auto msg(CreateMessage(*area, 1234, "From", "Title", "Line1\r\n"));
    msg.header().set_anony(anony_sender);
    EXPECT_TRUE(area->AddMessage(msg, {}));
  }

  auto a2(api->Open(sub, -1));
  const auto h = a2->ReadMessageHeader(1);
  ASSERT_TRUE(h);
  EXPECT_EQ(anony_sender, h->anony());
}

TEST_F(MsgApiTest, Resynch) {
  subboard_t sub{};
  sub.filename = "a1";
  ASSERT_TRUE(api->Create(sub, -1));
  auto area(api->Open(sub, -1));
  {
    auto m(CreateMessage(*area, 1, "From1", "Title1", "Line1\r\nLine2\r\n"));
    EXPECT_TRUE(area->AddMessage(m, {}));
    m.header().set_from_usernum(2);
    m.header().set_from("From2");
    m.header().set_title("Title2");
    EXPECT_TRUE(area->AddMessage(m, {}));
    m.header().set_from_usernum(3);
    m.header().set_from("From3");
    m.header().set_title("Title3");
    EXPECT_TRUE(area->AddMessage(m, {}));
  }

  // Re open the area, ensure that we read back the same first
  // two messages.
  auto a2(api->Open(sub, -1));
  auto m1 = a2->ReadMessage(1);
  EXPECT_EQ("From1", m1->header().from());
  auto m2 = a2->ReadMessage(2);
  EXPECT_EQ("From2", m2->header().from());

  // Delete message #1, now we should just have 1 message.
  EXPECT_TRUE(a2->DeleteMessage(1));
  EXPECT_EQ(2, a2->number_of_messages());

  // ResyncMessage should move this to message 1 since
  // we deleted the old 1.
  auto msgnum = 2;
  EXPECT_TRUE(a2->ResyncMessage(msgnum, m2->header()));
  EXPECT_EQ(1, msgnum);
}

// The text is kept as the BBS's reader shows it: blank lines and spaces are
// part of it (paragraphs, quotes, ASCII art). bbs/msgapi_legacy_compare_test
// checks this against the reader itself.
TEST_F(MsgApiTest, ReadMessage_KeepsBlankLinesAndIndentation) {
  subboard_t sub{};
  sub.filename = "a1";
  ASSERT_TRUE(api->Create(sub, -1));
  {
    auto area(api->Open(sub, -1));
    auto msg(CreateMessage(*area, 1, "From", "Title",
                           "Para one\r\n\r\n   indented  \r\n\r\n\r\nPara two\r\n\r\n\r\n"));
    EXPECT_TRUE(area->AddMessage(msg, {}));
  }
  auto a2(api->Open(sub, -1));
  const auto m = a2->ReadMessage(1);
  ASSERT_TRUE(m);
  EXPECT_EQ("Para one\r\n\r\n   indented  \r\n\r\n\r\nPara two\r\n\r\n\r\n", m->text().string());
  // The RE: and BY: lines that AddMessage added are still parsed out.
  EXPECT_EQ("To", m->header().to());
  EXPECT_EQ("Title", m->header().in_reply_to());
}

// Nothing after the control-Z that ends the text is read.
TEST_F(MsgApiTest, ReadMessage_StopsAtControlZ) {
  subboard_t sub{};
  sub.filename = "a1";
  ASSERT_TRUE(api->Create(sub, -1));
  {
    auto area(api->Open(sub, -1));
    auto msg(CreateMessage(*area, 1, "From", "Title", "Line1\r\nLine2\x1a\r\nJunk\r\n"));
    EXPECT_TRUE(area->AddMessage(msg, {}));
  }
  auto a2(api->Open(sub, -1));
  const auto m = a2->ReadMessage(1);
  ASSERT_TRUE(m);
  EXPECT_EQ("Line1\r\nLine2\r\n", m->text().string());
}

// AddMessage on subs carried on a network.
class MsgApiNetTest : public testing::Test {
public:
  void SetUp() override {
    // The SSM about posts waiting for validation goes to user #1.
    UserManager um(helper.config());
    User u{};
    User::CreateNewUserRecord(&u, 50, 20, 0, 0.1234f, {7, 11, 14, 13, 31, 10, 12, 9, 5, 3},
                              {7, 15, 15, 15, 112, 15, 15, 7, 7, 7});
    u.set_name("SYSOP");
    ASSERT_TRUE(um.writeuser(&u, 1));
  }

  // A sub on one network where we're a subscriber, so a post sent out on it
  // becomes one packet to the host.
  std::unique_ptr<MessageArea> CreateArea(net::network_type_t net_type, uint8_t anony,
                                          uint16_t host = 2) {
    net_ = helper.CreateTestNetwork(net_type);
    MessageApiOptions options;
    options.overflow_strategy = OverflowStrategy::delete_none;
    api_ = std::make_unique<WWIVMessageApi>(options, helper.config(),
                                            std::vector<net::Network>{net_},
                                            new NullLastReadImpl());
    sub_.filename = "a1";
    sub_.name = "Net Sub";
    sub_.anony = anony;
    subboard_network_data_t sn{};
    sn.stype = "TEST";
    sn.net_num = 0;
    sn.host = host;
    sub_.nets.push_back(sn);
    EXPECT_TRUE(api_->Create(sub_, -1));
    return api_->Open(sub_, -1);
  }

  static Message NewPost(MessageArea& area, const std::string& title, const std::string& to) {
    auto msg = area.CreateMessage();
    static uint32_t daten = 915192000;
    auto& h = msg.header();
    h.set_from_system(0);
    h.set_from_usernum(1);
    h.set_from("SYSOP #1");
    h.set_title(title);
    h.set_to(to);
    h.set_daten(daten++);
    msg.set_text("Hello\r\n");
    return msg;
  }

  // The packets written to the network's directory.
  [[nodiscard]] std::vector<net::NetPacket> packets() const { return packets(net_.dir); }

  // The packets written to a network directory.
  [[nodiscard]] static std::vector<net::NetPacket> packets(const std::filesystem::path& dir) {
    std::vector<net::NetPacket> result;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
      if (!e.path().filename().string().starts_with("p1-")) {
        continue;
      }
      File f(e.path());
      if (!f.Open(File::modeReadOnly | File::modeBinary)) {
        continue;
      }
      for (;;) {
        auto [packet, response] = net::read_packet(f, false);
        if (response != net::ReadNetPacketResponse::OK) {
          break;
        }
        result.push_back(packet);
      }
    }
    return result;
  }

  // Packets written to the network's directory.
  [[nodiscard]] int packets_sent() const {
    int count = 0;
    for (const auto& e : std::filesystem::directory_iterator(net_.dir)) {
      if (e.path().filename().string().starts_with("p1-")) {
        ++count;
      }
    }
    return count;
  }

  [[nodiscard]] int ssms_sent() const {
    const auto path = FilePath(helper.datadir(), SMW_DAT);
    if (!File::Exists(path)) {
      return 0;
    }
    return static_cast<int>(File(path).length() / sizeof(shortmsgrec));
  }

  [[nodiscard]] bool pending(MessageArea& area, int num) const {
    const auto h = area.ReadMessageHeader(num);
    return h && h->pending_network();
  }

  SdkHelper helper;
  net::Network net_;
  subboard_t sub_{};
  std::unique_ptr<MessageApi> api_;
};

TEST_F(MsgApiNetTest, Send) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0);
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m = NewPost(*area, "Title", "");
  ASSERT_TRUE(area->AddMessage(m, o));
  EXPECT_FALSE(pending(*area, 1));
  EXPECT_EQ(1, packets_sent());
  EXPECT_EQ(0, ssms_sent());
}

TEST_F(MsgApiNetTest, NotSentUnlessAsked) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0);
  auto m = NewPost(*area, "Title", "");
  ASSERT_TRUE(area->AddMessage(m, {}));
  EXPECT_FALSE(pending(*area, 1));
  EXPECT_EQ(0, packets_sent());
}

// Posts from here on a sub that needs network validation wait for the sysop,
// who is told once, not once for every post.
TEST_F(MsgApiNetTest, ValNet_HeldPending_OneSsm) {
  auto area = CreateArea(net::network_type_t::wwivnet, anony_val_net);
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m1 = NewPost(*area, "One", "");
  ASSERT_TRUE(area->AddMessage(m1, o));
  auto m2 = NewPost(*area, "Two", "");
  ASSERT_TRUE(area->AddMessage(m2, o));
  EXPECT_TRUE(pending(*area, 1));
  EXPECT_TRUE(pending(*area, 2));
  EXPECT_EQ(0, packets_sent());
  EXPECT_EQ(1, ssms_sent());
}

// As the BBS does for a co-sysop's post.
TEST_F(MsgApiNetTest, ValNet_SkipValidation) {
  auto area = CreateArea(net::network_type_t::wwivnet, anony_val_net);
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  o.skip_network_validation = true;
  auto m = NewPost(*area, "Title", "");
  ASSERT_TRUE(area->AddMessage(m, o));
  EXPECT_FALSE(pending(*area, 1));
  EXPECT_EQ(1, packets_sent());
  EXPECT_EQ(0, ssms_sent());
}

// A post from a network (network2) keeps the pending flag its caller gave it,
// and nothing is sent.  The sysop is told about the held one.
TEST_F(MsgApiNetTest, ValNet_FromNetwork) {
  auto area = CreateArea(net::network_type_t::wwivnet, anony_val_net);
  auto m1 = NewPost(*area, "Not held", "");
  m1.header().set_from_system(2);
  ASSERT_TRUE(area->AddMessage(m1, {}));
  auto m2 = NewPost(*area, "Held", "");
  m2.header().set_from_system(2);
  m2.header().set_pending_network(true);
  ASSERT_TRUE(area->AddMessage(m2, {}));
  EXPECT_FALSE(pending(*area, 1));
  EXPECT_TRUE(pending(*area, 2));
  EXPECT_EQ(0, packets_sent());
  EXPECT_EQ(1, ssms_sent());
}

// Only the first post from a network waiting for validation is SSMed.
TEST_F(MsgApiNetTest, ValNet_FromNetwork_OneSsm) {
  auto area = CreateArea(net::network_type_t::wwivnet, anony_val_net, 0);
  for (const auto* title : {"One", "Two"}) {
    auto m = NewPost(*area, title, "");
    m.header().set_from_system(2);
    m.header().set_pending_network(true);
    ASSERT_TRUE(area->AddMessage(m, {}));
  }
  EXPECT_EQ(0, packets_sent());
  EXPECT_EQ(1, ssms_sent());
}

// The sysop status shows the posts today that aren't local as net posts.
TEST_F(MsgApiNetTest, CountsPostsToday) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0);
  const auto counts = [this] {
    const auto s = StatusMgr(helper.datadir()).get_status();
    return std::make_pair(s->msgs_today(), s->localposts());
  };
  const auto [today, local] = counts();
  auto m1 = NewPost(*area, "Local", "");
  ASSERT_TRUE(area->AddMessage(m1, {}));
  EXPECT_EQ(std::make_pair(static_cast<uint16_t>(today + 1), static_cast<uint16_t>(local + 1)),
            counts());
  auto m2 = NewPost(*area, "From the network", "");
  m2.header().set_from_system(2);
  ASSERT_TRUE(area->AddMessage(m2, {}));
  EXPECT_EQ(std::make_pair(static_cast<uint16_t>(today + 2), static_cast<uint16_t>(local + 1)),
            counts());
}

// The BBS holds mail that's moved to a sub, also where posts don't need validation. valscan doesn't
// show it there, so the sysop isn't told to look for it.
TEST_F(MsgApiNetTest, NotValNet_Held_NoSsm) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0);
  auto m = NewPost(*area, "Held", "");
  m.header().set_pending_network(true);
  ASSERT_TRUE(area->AddMessage(m, {}));
  EXPECT_TRUE(pending(*area, 1));
  EXPECT_EQ(0, ssms_sent());
}

// A post that couldn't be saved here isn't sent out.
TEST_F(MsgApiNetTest, SaveFails_NotSent) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0);
  // With no header record, the post can't be added to the sub.
  const auto sub_fn = FilePath(helper.datadir(), "a1.sub");
  ASSERT_TRUE(File::Exists(sub_fn));
  std::filesystem::resize_file(sub_fn, 0);
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m = NewPost(*area, "Title", "");
  EXPECT_FALSE(area->AddMessage(m, o));
  EXPECT_EQ(0, packets_sent());
}

// Nor is the sysop told about a held post that couldn't be saved.
TEST_F(MsgApiNetTest, ValNet_SaveFails_NoSsm) {
  auto area = CreateArea(net::network_type_t::wwivnet, anony_val_net);
  const auto sub_fn = FilePath(helper.datadir(), "a1.sub");
  ASSERT_TRUE(File::Exists(sub_fn));
  std::filesystem::resize_file(sub_fn, 0);
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m = NewPost(*area, "Title", "");
  EXPECT_FALSE(area->AddMessage(m, o));
  EXPECT_EQ(0, ssms_sent());
}

// valscan only looks on subs that need validation, so a post marked pending
// on any other sub is sent anyway, and not left pending.
TEST_F(MsgApiNetTest, PendingFromCaller_NotValNet_Sent) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0);
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m = NewPost(*area, "Title", "");
  m.header().set_pending_network(true);
  ASSERT_TRUE(area->AddMessage(m, o));
  EXPECT_FALSE(pending(*area, 1));
  EXPECT_EQ(1, packets_sent());
  EXPECT_EQ(0, ssms_sent());
}

// On a sub we host, the post goes to every subscriber but us, even when we're
// in our own subscriber list.
TEST_F(MsgApiNetTest, Hosted_NotSentToSelf) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0, 0);
  ASSERT_TRUE(WriteSubcriberFile(FilePath(net_.dir, "nTEST.net"), {net_.sysnum, 5, 6}));
  {
    // A post isn't sent to a system that isn't in this list.
    DataFile<net_system_list_rec> systems(FilePath(net_.dir, BBSDATA_NET),
                                          File::modeBinary | File::modeCreateFile |
                                              File::modeReadWrite);
    ASSERT_TRUE(systems);
    auto num = 0;
    for (const auto sysnum : {net_.sysnum, uint16_t{5}, uint16_t{6}}) {
      net_system_list_rec n{};
      n.sysnum = sysnum;
      ASSERT_TRUE(systems.Write(num++, &n));
    }
  }
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m = NewPost(*area, "Title", "");
  ASSERT_TRUE(area->AddMessage(m, o));
  const auto sent = packets();
  ASSERT_EQ(1u, sent.size());
  EXPECT_EQ(net_.sysnum, +sent.front().nh.fromsys);
  EXPECT_EQ((std::vector<uint16_t>{5, 6}), sent.front().list);
}

// A sub carried on two networks: the post goes out on both, from this BBS's
// node on each, with the subtype each network uses.
TEST_F(MsgApiNetTest, TwoNetworks_SentOnBoth) {
  const net::Network net_a(net::network_type_t::wwivnet, "NetA", helper.CreatePath("neta"), 1);
  const net::Network net_b(net::network_type_t::wwivnet, "NetB", helper.CreatePath("netb"), 10);
  MessageApiOptions options;
  options.overflow_strategy = OverflowStrategy::delete_none;
  api_ = std::make_unique<WWIVMessageApi>(
      options, helper.config(), std::vector<net::Network>{net_a, net_b}, new NullLastReadImpl());
  sub_.filename = "a1";
  sub_.name = "Two Nets";
  subboard_network_data_t sa{};
  sa.stype = "TA";
  sa.net_num = 0;
  sa.host = 2;
  subboard_network_data_t sb{};
  sb.stype = "TB";
  sb.net_num = 1;
  sb.host = 20;
  sub_.nets = {sa, sb};
  ASSERT_TRUE(api_->Create(sub_, -1));
  auto area = api_->Open(sub_, -1);
  ASSERT_TRUE(area);

  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m = NewPost(*area, "Title", "");
  ASSERT_TRUE(area->AddMessage(m, o));

  const auto a_packets = packets(net_a.dir);
  ASSERT_EQ(1u, a_packets.size());
  EXPECT_EQ(2, +a_packets.front().nh.tosys);
  EXPECT_EQ(1, +a_packets.front().nh.fromsys);
  EXPECT_EQ(1, +a_packets.front().nh.fromuser);
  EXPECT_TRUE(a_packets.front().text().starts_with("TA\0Title\0SYSOP #1\r\n"s));

  const auto b_packets = packets(net_b.dir);
  ASSERT_EQ(1u, b_packets.size());
  EXPECT_EQ(20, +b_packets.front().nh.tosys);
  EXPECT_EQ(10, +b_packets.front().nh.fromsys);
  EXPECT_EQ(1, +b_packets.front().nh.fromuser);
  EXPECT_TRUE(b_packets.front().text().starts_with("TB\0Title\0SYSOP #1\r\n"s));
  // Both have the same text after the subtype.
  EXPECT_EQ(a_packets.front().text().substr(2), b_packets.front().text().substr(2));
}

// A post that just fits is sent whole, and one a byte longer is refused, with
// nothing saved or sent. See #1802.
TEST_F(MsgApiNetTest, NetworkLimit) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0);
  EXPECT_TRUE(area->has_network_post_limit());
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto fits = NewPost(*area, "Title", "Rushfan");
  fits.set_text("");
  const std::string body(net::kMaxNetworkPostLength - area->network_post_length(fits, o), 'x');
  auto too_long = NewPost(*area, "Title", "Rushfan");
  too_long.set_text(body + "x");
  EXPECT_FALSE(area->AddMessage(too_long, o));
  EXPECT_EQ(0, area->number_of_messages());
  EXPECT_EQ(0, packets_sent());

  fits.set_text(body);
  ASSERT_TRUE(area->AddMessage(fits, o));
  const auto sent = packets();
  ASSERT_EQ(1u, sent.size());
  // The packet has the subtype and a NUL too.
  EXPECT_EQ(net::kMaxNetworkPostLength + 5, +sent.front().nh.length);
  EXPECT_TRUE(sent.front().text().ends_with(body));
}

// One held for validation would be sent later, so it's refused too.
TEST_F(MsgApiNetTest, NetworkLimit_ValNet) {
  auto area = CreateArea(net::network_type_t::wwivnet, anony_val_net);
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m = NewPost(*area, "Title", "");
  m.set_text(std::string(net::kMaxNetworkPostLength, 'x'));
  EXPECT_FALSE(area->AddMessage(m, o));
  EXPECT_EQ(0, area->number_of_messages());
  EXPECT_EQ(0, ssms_sent());
}

// A post that isn't being sent, such as one that came from a network, has no
// limit.
TEST_F(MsgApiNetTest, NetworkLimit_NotSent) {
  auto area = CreateArea(net::network_type_t::wwivnet, 0);
  auto m = NewPost(*area, "Title", "");
  m.set_text(std::string(40000, 'x'));
  EXPECT_TRUE(area->AddMessage(m, {}));
}

// Nor does one on an FTN network.
TEST_F(MsgApiNetTest, NetworkLimit_Ftn) {
  auto area = CreateArea(net::network_type_t::ftn, 0);
  EXPECT_FALSE(area->has_network_post_limit());
  MessageAreaOptions o{};
  o.send_post_to_network = true;
  auto m = NewPost(*area, "Title", "");
  const std::string body(40000, 'x');
  m.set_text(body);
  ASSERT_TRUE(area->AddMessage(m, o));
  const auto sent = packets();
  ASSERT_EQ(1u, sent.size());
  EXPECT_TRUE(sent.front().text().ends_with(body));
}

// On an FTN sub the To: name goes in a ^D0FidoAddr line, except for All in
// any case.
TEST_F(MsgApiNetTest, Ftn_FidoAddr) {
  auto area = CreateArea(net::network_type_t::ftn, 0);
  auto m1 = NewPost(*area, "One", "Rushfan");
  ASSERT_TRUE(area->AddMessage(m1, {}));
  auto m2 = NewPost(*area, "Two", "all");
  ASSERT_TRUE(area->AddMessage(m2, {}));

  const auto r1 = area->ReadMessage(1);
  ASSERT_TRUE(r1);
  EXPECT_NE(std::string::npos, r1->text().string().find("\x04" "0FidoAddr: Rushfan\r\n"));
  const auto r2 = area->ReadMessage(2);
  ASSERT_TRUE(r2);
  EXPECT_EQ(std::string::npos, r2->text().string().find("FidoAddr"));
}

// Max Msgs 0 means no limit, not that every post is one too many.
TEST_F(MsgApiTest, DeleteExcess_NoLimit) {
  MessageApiOptions options;
  options.overflow_strategy = OverflowStrategy::delete_all;
  api = std::make_unique<WWIVMessageApi>(options, helper.config(), std::vector<net::Network>{},
                                         new NullLastReadImpl());
  subboard_t sub{};
  sub.filename = "a1";
  sub.storage_type = 2;
  sub.maxmsgs = 0;
  ASSERT_TRUE(api->Create(sub, -1));
  auto area = api->Open(sub, -1);
  for (const auto* title : {"One", "Two"}) {
    auto m = CreateMessage(*area, 1, "From", title, "Text\r\n");
    ASSERT_TRUE(area->AddMessage(m, {}));
  }
  EXPECT_EQ(2, area->number_of_messages());
}

// When every message is locked, a new one takes the place of the oldest. Only that one is deleted,
// even if the sub has more messages than Max Msgs.
TEST_F(MsgApiTest, DeleteExcess_AllLocked) {
  MessageApiOptions options;
  options.overflow_strategy = OverflowStrategy::delete_all;
  api = std::make_unique<WWIVMessageApi>(options, helper.config(), std::vector<net::Network>{},
                                         new NullLastReadImpl());
  subboard_t sub{};
  sub.filename = "a1";
  sub.storage_type = 2;
  sub.maxmsgs = 50;
  ASSERT_TRUE(api->Create(sub, -1));
  auto area = api->Open(sub, -1);
  for (const auto* title : {"One", "Two", "Three"}) {
    auto m = CreateMessage(*area, 1, "From", title, "Text\r\n");
    m.header().set_locked(true);
    ASSERT_TRUE(area->AddMessage(m, {}));
  }
  area->set_max_messages(1);
  auto m = CreateMessage(*area, 1, "From", "Four", "Text\r\n");
  ASSERT_TRUE(area->AddMessage(m, {}));
  ASSERT_EQ(3, area->number_of_messages());
  EXPECT_EQ("Two", area->ReadMessageHeader(1)->title());
  EXPECT_EQ("Four", area->ReadMessageHeader(3)->title());
}

// User 0 is everyone without a user number, so it can't identify a post.
TEST_F(MsgApiTest, Exists_UserZero) {
  subboard_t sub{};
  sub.filename = "a1";
  sub.storage_type = 2;
  sub.maxmsgs = 50;
  ASSERT_TRUE(api->Create(sub, -1));
  auto area = api->Open(sub, -1);
  for (const uint16_t user : {0, 1}) {
    auto m = CreateMessage(*area, user, "From", "Title", "Text\r\n");
    m.header().set_from_system(5);
    ASSERT_TRUE(area->AddMessage(m, {}));
    EXPECT_EQ(user != 0, area->Exists(m.header().daten(), "Title", 5, user));
  }
}

TEST_F(MsgApiTest, SeveralPosts) {
  subboard_t sub{};
  sub.filename = "a1";
  sub.storage_type = 2;
  sub.maxmsgs = 50;
  ASSERT_TRUE(api->Create(sub, -1));
  auto area = api->Open(sub, -1);
  for (const auto* title : {"1", "2", "3", "4", "5"}) {
    auto m = CreateMessage(*area, 1, "From", title, "Text\r\n");
    ASSERT_TRUE(area->AddMessage(m, {}));
  }

  // Searching forward finds the post, not just the next one.
  auto four = area->ReadMessage(4);
  ASSERT_TRUE(four);
  auto n = 1;
  EXPECT_TRUE(area->ResyncMessage(n, four->header()));
  EXPECT_EQ(4, n);

  // There's nothing past the end.
  EXPECT_FALSE(area->ReadMessage(6));
  EXPECT_FALSE(area->ReadMessageHeader(6));

  // The last post's record stays in the file when it's deleted.
  const auto five = area->ReadMessageHeader(5);
  ASSERT_TRUE(five);
  EXPECT_TRUE(area->Exists(five->daten(), "5", 0, 1));
  ASSERT_TRUE(area->DeleteMessage(5));
  EXPECT_FALSE(area->Exists(five->daten(), "5", 0, 1));
}

class MessageAreaLockTest : public MsgApiTest {
protected:
  void SetUp() override {
    MsgApiTest::SetUp();
    sub.filename = "a1";
    sub.storage_type = 2;
    sub.maxmsgs = 50;
    ASSERT_TRUE(api->Create(sub, -1));
    area = api->Open(sub, -1);
    for (const auto* title : {"1", "2", "3"}) {
      Add(title);
    }
  }

  void Add(const std::string& title) {
    auto m = CreateMessage(*area, 1, "From", title, "Text\r\n");
    ASSERT_TRUE(area->AddMessage(m, {}));
  }

  std::string Titles() {
    std::string s;
    for (auto i = 1; i <= area->number_of_messages(); i++) {
      const auto h = area->ReadMessageHeader(i);
      s += h ? h->title() : "?";
    }
    return s;
  }

  subboard_t sub{};
  std::unique_ptr<MessageArea> area;
};

TEST_F(MessageAreaLockTest, Exclusive) {
  ASSERT_TRUE(area->Lock(MessageArea::LockType::exclusive));
  EXPECT_EQ("123", Titles());
  EXPECT_TRUE(area->DeleteMessage(1));
  Add("4");
  auto h = area->ReadMessageHeader(2);
  ASSERT_TRUE(h);
  h->set_title("three");
  h->set_locked(true);
  EXPECT_TRUE(area->WriteMessageHeader(2, *h));
  EXPECT_EQ("2three4", Titles());
  area->Unlock();

  EXPECT_EQ("2three4", Titles());
  const auto m = area->ReadMessage(2);
  ASSERT_TRUE(m);
  EXPECT_TRUE(m->header().locked());
  EXPECT_EQ("From", m->header().from());
  EXPECT_TRUE(m->text().string().contains("Text"));
}

TEST_F(MessageAreaLockTest, Shared) {
  ASSERT_TRUE(area->Lock(MessageArea::LockType::shared));
  EXPECT_EQ("123", Titles());
  const auto h = area->ReadMessageHeader(1);
  ASSERT_TRUE(h);
  EXPECT_FALSE(area->WriteMessageHeader(2, *h));
  // The text must survive too.
  EXPECT_FALSE(area->DeleteMessage(1));
  auto four = CreateMessage(*area, 1, "Other", "4", "Other\r\n");
  EXPECT_FALSE(area->AddMessage(four, {}));
  area->Unlock();
  EXPECT_TRUE(area->AddMessage(four, {}));
  const auto one = area->ReadMessage(1);
  ASSERT_TRUE(one);
  EXPECT_EQ("From", one->header().from());
  EXPECT_EQ("1234", Titles());

  // Locking it again changes the lock.
  ASSERT_TRUE(area->Lock(MessageArea::LockType::shared));
  ASSERT_TRUE(area->Lock(MessageArea::LockType::exclusive));
  EXPECT_TRUE(area->WriteMessageHeader(2, *h));
  EXPECT_EQ("1134", Titles());
}

TEST_F(MessageAreaLockTest, WriteMessageHeader_NoSuchMessage) {
  const auto h = area->ReadMessageHeader(1);
  ASSERT_TRUE(h);
  EXPECT_FALSE(area->WriteMessageHeader(0, *h));
  EXPECT_FALSE(area->WriteMessageHeader(4, *h));
  EXPECT_EQ("123", Titles());
}

TEST_F(MessageAreaLockTest, ResyncMessage_Gone) {
  const auto h = area->ReadMessageHeader(2);
  ASSERT_TRUE(h);
  ASSERT_TRUE(area->DeleteMessage(2));
  auto n = 2;
  EXPECT_FALSE(area->ResyncMessage(n, *h));
  EXPECT_EQ(1, n);
}

// A post from an old BBS, whose text isn't in the .dat file.
TEST_F(MessageAreaLockTest, OldStorageType) {
  const auto h = area->ReadMessageHeader(1);
  ASSERT_TRUE(h);
  auto p = h->data();
  p.msg.storage_type = 1;
  ASSERT_TRUE(area->WriteMessageHeader(1, MessageHeader(p, "", "", "", api.get())));
  EXPECT_FALSE(area->ReadMessage(1));
  EXPECT_TRUE(area->ReadMessageHeader(1));
  EXPECT_TRUE(area->DeleteMessage(1));
  EXPECT_EQ("23", Titles());
}

// Making the list of posts again keeps the text file.
TEST_F(MessageAreaLockTest, Create_TextFileExists) {
  const auto text = FilePath(helper.msgsdir(), "a1.dat");
  const auto size = File(text).length();
  area.reset();
  File::Remove(FilePath(helper.datadir(), "a1.sub"));
  ASSERT_TRUE(api->Create(sub, -1));
  EXPECT_EQ(size, File(text).length());
  area = api->Open(sub, -1);
  EXPECT_EQ("", Titles());
  Add("4");
  EXPECT_EQ("4", Titles());
}
