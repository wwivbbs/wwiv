/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2014-2022, WWIV Software Services               */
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
#include "bbs/basic/next/type_ahead_test_util.h"
#include "bbs/bbs_helper.h"
#include "bbs/message_file.h"
#include "bbs/msgbase1.h"
#include "bbs/msgscan.h"
#include "bbs/netsup.h"
#include "bbs/qwk/qwk_reply.h"
#include "bbs/subacc.h"
#include "common/message_editor_data.h"
#include "core/datafile.h"
#include "core/file.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/fido/fido_address.h"
#include "sdk/filenames.h"
#include "sdk/names.h"
#include "sdk/net/networks.h"
#include "sdk/net/packets.h"
#include "sdk/status.h"
#include "sdk/subxtr.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"
#include <filesystem>

#include "gtest/gtest.h"

using namespace std::string_literals;
using namespace wwiv::common;
using namespace wwiv::strings;
using namespace wwiv::sdk;
using namespace wwiv::sdk::fido;
using namespace wwiv::core;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;

TEST(Msgbase1Test, Smoke) {}

TEST(Msgbase1Test, AddFtnMsgid_Smoke) {
  BbsHelper helper;
  helper.SetUp();

  MessageEditorData data("Random Username");
  const std::string msgid = "1:2/3 deadbeef";
  FidoAddress addr("1:2/3");
  data.text = "Hello World\r\n\004"
              "0MSGID 1:2/3 deadbeef\r\nHello World2\r\n";
  add_ftn_msgid(*a()->config(), addr, msgid, &data);
  
  // One one gone
  ASSERT_EQ(std::string::npos, data.text.find("MSGID 1:2/3 deadbeef"));
  // Reply line added right.
  ASSERT_NE(std::string::npos, data.text.find("REPLY: 1:2/3 deadbeef\r\n"));
}

// send_net_post: the packets a post from this BBS becomes on the sub's
// networks.
class SendNetPostTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    ASSERT_TRUE(helper.files().Mkdir("msgs"));
    a()->init_status_and_instances_for_test();
    AddNetwork("NetA", 1);
    AddNetwork("NetB", 10);
    sub_.filename = "s1";
    sub_.name = "Net Sub";
  }

  void AddNetwork(const std::string& name, uint16_t sysnum) {
    const auto dir = helper.files().CreateTempFilePath(name + "/x").parent_path();
    std::filesystem::create_directories(dir);
    const auto num = a()->nets().size();
    // The BBS appends file names to a network's directory, which ends in a
    // separator, as it does in WWIV's network config.
    const std::filesystem::path dir_with_slash = StrCat(dir.string(), File::pathSeparatorChar);
    ASSERT_TRUE(a()->nets().insert(static_cast<int>(num),
                                   Network(network_type_t::wwivnet, name, dir_with_slash, sysnum)));
  }

  void AddSubNet(int net_num, const std::string& stype, uint16_t host) {
    subboard_network_data_t sn{};
    sn.stype = stype;
    sn.net_num = static_cast<int16_t>(net_num);
    sn.host = host;
    sub_.nets.push_back(sn);
  }

  // A post by user #1 here, saved as the BBS's post() saves it.
  postrec NewPost() {
    postrec p{};
    to_char_array(p.title, "Hello");
    p.ownersys = 0;
    p.owneruser = 1;
    p.daten = 915192000;
    p.msg.storage_type = 2;
    EXPECT_TRUE(savefile(std::string(kText), &p.msg, sub_.filename));
    return p;
  }

  // The packets written to network net_num's outbound file.
  static std::vector<NetPacket> packets(int net_num) {
    std::vector<NetPacket> result;
    File f(FilePath(a()->nets()[net_num].dir, StrCat("p1", a()->network_extension())));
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

  static constexpr char kText[] = "SYSOP #1\r\nFri Jan 01 12:00:00 1999\r\nBody\r\n";
  BbsHelper helper;
  subboard_t sub_{};
};

TEST_F(SendNetPostTest, OneNetwork_ToHost) {
  AddSubNet(0, "TA", 2);
  auto p = NewPost();
  send_net_post(&p, sub_);
  const auto a_packets = packets(0);
  ASSERT_EQ(1u, a_packets.size());
  const auto& pk = a_packets.front();
  EXPECT_EQ(main_type_new_post, pk.nh.main_type);
  EXPECT_EQ(2, pk.nh.tosys);
  EXPECT_EQ(1, pk.nh.fromsys);
  EXPECT_EQ(1, pk.nh.fromuser);
  EXPECT_EQ(0, pk.nh.list_len);
  EXPECT_EQ("TA\0Hello\0"s + kText, pk.text());
}

// The post goes out on every network; on the second the BBS gates it, and
// it comes from this BBS's node there.
TEST_F(SendNetPostTest, TwoNetworks_SentOnBoth) {
  AddSubNet(0, "TA", 2);
  AddSubNet(1, "TB", 20);
  auto p = NewPost();
  send_net_post(&p, sub_);
  const auto a_packets = packets(0);
  ASSERT_EQ(1u, a_packets.size());
  EXPECT_EQ(2, a_packets.front().nh.tosys);
  EXPECT_EQ("TA\0Hello\0"s + kText, a_packets.front().text());

  const auto b_packets = packets(1);
  ASSERT_EQ(1u, b_packets.size());
  const auto& pk = b_packets.front();
  EXPECT_EQ(main_type_new_post, pk.nh.main_type);
  EXPECT_EQ(20, pk.nh.tosys);
  EXPECT_EQ(10, pk.nh.fromsys);
  EXPECT_EQ(1, pk.nh.fromuser);
  // The name line keeps its line break.
  EXPECT_EQ("TB\0Hello\0"s + kText, pk.text());
}


// Gating a post rewrites its From name, which can be longer than before, so a
// post already cut to the network's limit is cut again to fit in the longest
// packet net38 handles. See #1802.
TEST_F(SendNetPostTest, Gated_LongerName_FitsInPacket) {
  auto text = "Hello\0JOE #1 @5\r\nFri Jan 01 12:00:00 1999\r\n"s;
  text.resize(kMaxNetworkPostLength, 'x');
  net_header_rec nh{};
  nh.tosys = 20;
  nh.fromsys = 5;
  nh.fromuser = 1;
  nh.main_type = main_type_new_post;
  nh.length = kMaxNetworkPostLength;
  gate_msg(&nh, text.data(), 1, "GENERAL", {}, 0);

  const auto b_packets = packets(1);
  ASSERT_EQ(1u, b_packets.size());
  const auto& pk = b_packets.front();
  EXPECT_EQ(kMaxNetworkPacketLength, +pk.nh.length);
  // All of the packet was written, so the next one starts where it should.
  EXPECT_EQ(kMaxNetworkPacketLength, pk.text().size());
  EXPECT_TRUE(pk.text().starts_with("GENERAL\0Hello\0``JOE`` #1@5.NetA\r\n"s));
}

// Posting with post() and from a QWK reply packet, on a sub that's first set up by each test.
class PostTest : public SendNetPostTest {
protected:
  void SetUp() override {
    SendNetPostTest::SetUp();
    a()->config()->max_subs(64);
    helper.config().max_users(10);
    helper.config().raw_config().userreclen = sizeof(userrec);
    a()->init_users_for_test();
    ASSERT_TRUE(a()->names()->Add("WRITER", 1));
    auto& u = *helper.user();
    u.set_name("WRITER");
    u.clear_flag(User::flag_ansi);
    u.default_editor(0);
    ASSERT_TRUE(a()->users()->writeuser(&u, 1));
    helper.sess().user_num(1);
    helper.sess().effective_sl(10);
    slrec sl{};
    sl.posts = 100;
    a()->config()->sl(10, sl);
    a()->config()->sl(255, sl);
    ASSERT_TRUE(helper.files().Mkdir("temp"));
    helper.sess().dirs().temp_directory(helper.files().Dir("temp").string());
    sub_.storage_type = 2;
    sub_.maxmsgs = 3;
  }

  void TearDown() override { close_sub(); }

  // Makes the sub, after the test has changed sub_.
  void MakeSub() {
    helper.CreateStatusFile();
    // The BBS reads the networks and subs from their files.
    ASSERT_TRUE(a()->nets().Save());
    Subs subs(a()->config()->datadir(), a()->nets().networks(), 0);
    ASSERT_TRUE(subs.add(sub_));
    ASSERT_TRUE(subs.Save());
    a()->init_message_areas_for_test();
    a()->usub.clear();
    usersubrec u{};
    u.keys = "1";
    u.subnum = 0;
    a()->usub.push_back(u);
    a()->set_current_user_sub_num(0);
    ASSERT_TRUE(iscan(0));
  }

  static void Post(const std::string& title, const std::string& text = "Text",
                   const PostData& data = {}) {
    wwiv::bbs::basic::type_ahead::TypeAhead(StrCat(title, "\r", text, "\r/S\r"));
    post(data);
    wwiv::bbs::basic::type_ahead::StopTypingAhead();
  }

  void QwkPost(const std::string& title, const std::string& to = "ALL") {
    helper.io()->push_local_keys("Y");
    wwiv::bbs::qwk::qwk_post_text("Qwk text\r\n", to, title, 0);
  }

  static void SetStatus(int num, uint8_t status) {
    ASSERT_TRUE(open_sub(true));
    auto p = *get_post(num);
    p.status = status;
    write_post(num, &p);
    close_sub();
  }

  // The titles of the posts. A locked one has a * and a pending one a ?.
  static std::string Titles() {
    std::string s;
    EXPECT_TRUE(iscan(0));
    for (int i = 1; i <= a()->GetNumMessagesInCurrentMessageArea(); i++) {
      const auto& p = *get_post(i);
      s += StrCat(s.empty() ? "" : " ", p.title, p.status & status_no_delete ? "*" : "",
                  p.status & status_pending_net ? "?" : "");
    }
    return s;
  }

  static std::string Text(int num) {
    return readfile(&get_post(num)->msg, a()->current_sub().filename).value_or("(none)");
  }

  // The packets waiting to be sent on network net_num.
  static std::vector<NetPacket> sent(int net_num) {
    std::vector<NetPacket> result;
    for (const auto& e : std::filesystem::directory_iterator(a()->nets()[net_num].dir)) {
      if (!e.path().filename().string().starts_with("p1")) {
        continue;
      }
      File f(e.path());
      EXPECT_TRUE(f.Open(File::modeReadOnly | File::modeBinary));
      for (;;) {
        auto [packet, response] = read_packet(f, false);
        if (response != ReadNetPacketResponse::OK) {
          break;
        }
        result.push_back(packet);
      }
    }
    return result;
  }

  // The number of short messages waiting for the sysop.
  static int ssms() {
    File f(FilePath(a()->config()->datadir(), "smw.dat"));
    return static_cast<int>(f.length() / sizeof(shortmsgrec));
  }
};

TEST_F(PostTest, Local) {
  MakeSub();
  const auto before = a()->status_manager()->get_status();
  Post("Hello", "Line one\r\rLine two");
  EXPECT_EQ("Hello", Titles());
  const auto p = *get_post(1);
  EXPECT_EQ(0, p.ownersys);
  EXPECT_EQ(1, p.owneruser);
  EXPECT_EQ(0, p.status);
  EXPECT_EQ(0, p.anony);
  EXPECT_EQ(before->qscanptr(), p.qscan);
  const auto text = Text(1);
  EXPECT_TRUE(text.starts_with("Writer #1")) << text;
  EXPECT_TRUE(text.ends_with("Line one\r\n\r\nLine two\r\n")) << text;
  // The author is there only once.
  EXPECT_EQ(text.rfind("Writer"), text.find("Writer")) << text;

  const auto& u = *helper.user();
  EXPECT_EQ(1, u.messages_posted());
  EXPECT_EQ(1, u.posts_today());
  EXPECT_EQ(0, u.posts_net());
  const auto after = a()->status_manager()->get_status();
  EXPECT_EQ(before->msgs_today() + 1, after->msgs_today());
  EXPECT_EQ(before->localposts() + 1, after->localposts());
  EXPECT_EQ(before->qscanptr() + 1, after->qscanptr());
}

TEST_F(PostTest, Unvalidated) {
  MakeSub();
  helper.user()->set_restrict(User::restrictValidate);
  Post("Hello");
  EXPECT_EQ("Hello", Titles());
  EXPECT_EQ(status_unvalidated, get_post(1)->status);
}

TEST_F(PostTest, FullSub) {
  MakeSub();
  for (const auto* t : {"one", "two", "three"}) {
    Post(t);
  }
  SetStatus(1, status_no_delete);
  Post("four");
  EXPECT_EQ("one* three four", Titles());
  // If they're all locked, the oldest one goes.
  SetStatus(2, status_no_delete);
  SetStatus(3, status_no_delete);
  Post("five");
  EXPECT_EQ("three* four* five", Titles());
  QwkPost("six");
  EXPECT_EQ("three* four* six", Titles());
}

TEST_F(PostTest, TwoNetworks) {
  AddSubNet(0, "TA", 2);
  AddSubNet(1, "TB", 20);
  MakeSub();
  Post("Hello");
  EXPECT_EQ("Hello", Titles());
  const auto text = Text(1);
  EXPECT_TRUE(text.starts_with("Writer #1 @1\r\n")) << text;

  const auto as = sent(0);
  ASSERT_EQ(1u, as.size());
  EXPECT_EQ(main_type_new_post, as.front().nh.main_type);
  EXPECT_EQ(2, as.front().nh.tosys);
  EXPECT_EQ(1, as.front().nh.fromsys);
  EXPECT_EQ(1, as.front().nh.fromuser);
  EXPECT_EQ("TA\0Hello\0"s + text, as.front().text());

  // The author has our system number on the second network.
  const auto bs = sent(1);
  ASSERT_EQ(1u, bs.size());
  EXPECT_EQ(20, bs.front().nh.tosys);
  EXPECT_EQ(10, bs.front().nh.fromsys);
  EXPECT_EQ(1, bs.front().nh.fromuser);
  EXPECT_EQ("TB\0Hello\0Writer #1 @10"s + text.substr(text.find("\r\n")), bs.front().text());
  EXPECT_EQ(1, helper.user()->posts_net());
}

TEST_F(PostTest, NeedsValidation) {
  AddSubNet(0, "TA", 2);
  sub_.anony = anony_val_net;
  MakeSub();
  Post("one");
  EXPECT_EQ("one?", Titles());
  EXPECT_EQ(1, ssms());
  // The sysop is told only about the first one.
  QwkPost("two");
  EXPECT_EQ("one? two?", Titles());
  EXPECT_EQ(1, ssms());
  EXPECT_TRUE(sent(0).empty());

  // A cosysop's new post is sent, but not a reply.
  helper.sess().effective_sl(255);
  Post("three");
  EXPECT_EQ("one? two? three", Titles());
  EXPECT_EQ(1u, sent(0).size());
  PostReplyToData reply;
  reply.title = "one";
  reply.name = "Writer #1 @1";
  Post("four", "Text", PostData(reply));
  EXPECT_EQ("two? three four?", Titles());
  EXPECT_EQ(1u, sent(0).size());
}

// A post that came in on NetB is moved to a sub on NetA: it's gated there, with its author's
// system and network in the name. Here it keeps its text, author, date and lock.
TEST_F(PostTest, Moved) {
  AddSubNet(0, "TA", 2);
  sub_.anony = anony_val_net;
  MakeSub();
  helper.sess().effective_sl(255);
  Post("one");
  const auto text =
      StrCat("JOE #1 @5\r\n", daten_to_wwivnet_time(915192000), "\r\nRE: Hi\r\nBody\r\n");
  auto p = *get_post(1);
  to_char_array(p.title, "Hello");
  p.ownersys = 5;
  p.owneruser = 1;
  p.daten = 915192000;
  p.status = status_post_new_net | status_no_delete;
  p.network.network_msg.net_number = 1;
  ASSERT_TRUE(savefile(text, &p.msg, a()->current_sub().filename));
  ASSERT_TRUE(open_sub(true));
  write_post(1, &p);
  close_sub();
  ASSERT_EQ(1u, sent(0).size());

  a()->init_file_areas_for_test();
  a()->init_conferences_for_test();
  auto msg_num = 1;
  ASSERT_STREQ("Hello", get_post(msg_num)->title);
  const auto before = a()->status_manager()->get_status();
  helper.io()->push_local_keys("1N");
  HandleMessageMove(msg_num);

  // It was sent, so it isn't waiting to be sent too.
  EXPECT_EQ("Hello* Hello*", Titles());
  const auto moved = *get_post(2);
  EXPECT_EQ(text, Text(2));
  EXPECT_EQ(5, moved.ownersys);
  EXPECT_EQ(1, moved.owneruser);
  EXPECT_EQ(p.daten, moved.daten);
  EXPECT_EQ(p.status, moved.status);
  EXPECT_EQ(1, moved.network.network_msg.net_number);
  EXPECT_GT(moved.qscan, p.qscan);
  // It isn't a new post, so it isn't in today's counts.
  const auto after = a()->status_manager()->get_status();
  EXPECT_EQ(before->msgs_today(), after->msgs_today());
  EXPECT_EQ(before->localposts(), after->localposts());
  const auto packets = sent(0);
  ASSERT_EQ(2u, packets.size());
  EXPECT_EQ("TA\0Hello\0``JOE`` #1@5.NetB"s + text.substr(text.find("\r\n")),
            packets.back().text());
  EXPECT_EQ(0, ssms());
}

// We host the sub. System 99 subscribes to it, but isn't in the network's list of systems.
TEST_F(PostTest, Host_UnknownSubscriber) {
  AddSubNet(0, "TA", 0);
  const auto& dir = a()->nets()[0].dir;
  {
    TextFile subscribers(FilePath(dir, "nTA.net"), "wt");
    subscribers.Write("3\n99\n");
    DataFile<net_system_list_rec> systems(
        FilePath(dir, BBSDATA_NET), File::modeBinary | File::modeCreateFile | File::modeReadWrite);
    net_system_list_rec n{};
    n.sysnum = 3;
    n.forsys = 3;
    ASSERT_TRUE(systems && systems.Write(0, &n));
  }
  MakeSub();
  Post("Hello");
  const auto packets = sent(0);
  ASSERT_EQ(1u, packets.size());
  EXPECT_EQ(std::vector<uint16_t>{3}, packets.front().list);
}

// The post is kept whole here, and cut short for the network.
TEST_F(PostTest, TooLongForTheNetwork) {
  AddSubNet(0, "TA", 2);
  MakeSub();
  const auto line = StrCat(std::string(70, 'x'), "\r\n");
  std::string text;
  while (text.size() < 33000) {
    text += line;
  }
  helper.io()->push_local_keys("Y");
  wwiv::bbs::qwk::qwk_post_text(text, "ALL", "Long", 0);
  EXPECT_EQ("Long", Titles());
  EXPECT_GT(Text(1).size(), 33000u);
  const auto packets = sent(0);
  ASSERT_EQ(1u, packets.size());
  EXPECT_LE(packets.front().text().size(), kMaxNetworkPacketLength);
  EXPECT_GE(packets.front().text().size(), kMaxNetworkPostLength);
}

TEST_F(PostTest, Qwk) {
  AddSubNet(0, "TA", 2);
  MakeSub();
  const auto before = a()->status_manager()->get_status();
  QwkPost("Hello", "BOB");
  EXPECT_EQ("Hello", Titles());
  const auto p = *get_post(1);
  EXPECT_EQ(0, p.ownersys);
  EXPECT_EQ(1, p.owneruser);
  const auto text = Text(1);
  EXPECT_TRUE(text.starts_with("Writer #1 @1\r\n")) << text;
  EXPECT_TRUE(text.contains("\r\n\x04"
                            "0FidoAddr: BOB\r\nQwk text\r\n"))
      << text;
  const auto packets = sent(0);
  ASSERT_EQ(1u, packets.size());
  EXPECT_EQ("TA\0Hello\0"s + text, packets.front().text());
  EXPECT_EQ(1, helper.user()->messages_posted());
  EXPECT_EQ(1, helper.user()->posts_today());
  EXPECT_EQ(1, helper.user()->posts_net());
  const auto after = a()->status_manager()->get_status();
  EXPECT_EQ(before->msgs_today() + 1, after->msgs_today());
  EXPECT_EQ(before->localposts() + 1, after->localposts());
}
