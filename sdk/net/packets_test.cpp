/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*              Copyright (C)2017-2022, WWIV Software Services            */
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
#include "core/datetime.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "sdk/filenames.h"
#include "sdk/net/packets.h"
#include "sdk/sdk_helper.h"
#include "gtest/gtest.h"
#include <set>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::strings;

class PacketsTest : public testing::Test {
public:
  PacketsTest(){};
  std::string CreateFakePacketText(const std::string& subtype, const std::string& title,
                                   const std::string& sender, const std::string& text) {
    std::string result;
    result.reserve(500);
    result.append(subtype);
    result.push_back(0);
    result.append(title);
    result.push_back(0);
    result.append(sender).append("\r\n");

    const auto now = daten_t_now();
    const auto date = daten_to_wwivnet_time(now);
    result.append(date).append("\r\n");
    result.append(text);
    result.push_back(26);
    result.shrink_to_fit();

    return result;
  }

  NetPacket CreatePacket(const std::string& subtype, const std::string& title,
                         const std::string& sender, const std::string& text) {
    const auto packet_text = CreateFakePacketText(subtype, title, sender, text);
    const auto now = daten_t_now();

    net_header_rec nh{};
    nh.daten = now;
    nh.fromsys = 1;
    nh.tosys = 2;
    nh.fromuser = 1;
    nh.touser = 2;
    nh.length = packet_text.size();
    nh.main_type = main_type_new_post;
    nh.method = 0;
    nh.list_len = 0;
    return NetPacket(nh, {}, packet_text);
  }

protected:
  SdkHelper sdk_helper_;
};

TEST_F(PacketsTest, GetNetInfoFileInfo_Smoke) {
  std::string text;
  text.push_back(1);
  text.push_back(0);
  text += "BINKP";
  text.push_back(0);
  text += "Hello World";
  ASSERT_EQ(19, wwiv::stl::ssize(text));

  net_header_rec nh{};
  nh.daten = daten_t_now();
  nh.method = 0;
  nh.main_type = main_type_file;
  nh.minor_type = net_info_file;
  NetPacket p(nh, {}, text);

  auto info = GetNetInfoFileInfo(p);
  ASSERT_TRUE(info.valid);
  EXPECT_EQ("binkp.net", info.filename);
  EXPECT_TRUE(info.overwrite);
  EXPECT_EQ("Hello World", info.data);
}

TEST_F(PacketsTest, UpdateRouting_Smoke) {
  const std::string body = "Hello World";

  const auto packet_text = CreateFakePacketText("MYSUB", "This is a title", "Sysop #1", body);
  const auto now = daten_t_now();

  net_header_rec nh{};
  nh.daten = now;
  nh.fromsys = 1;
  nh.tosys = 2;
  nh.fromuser = 1;
  nh.touser = 1;
  nh.length = packet_text.size();
  nh.main_type = main_type_new_post;
  nh.method = 0;
  nh.list_len = 0;
  NetPacket packet(nh, {}, packet_text);

  Network net{};
  net.dir = "Z:\\";
  net.name = "My Network";
  net.sysnum = 2;
  net.type = network_type_t::wwivnet;
  packet.UpdateRouting(net);

  auto iter = std::begin(packet.text());
  get_message_field(packet.text(), iter, {'\0', '\r', '\n'}, 80);
  get_message_field(packet.text(), iter, {'\0', '\r', '\n'}, 80);
  get_message_field(packet.text(), iter, {'\0', '\r', '\n'}, 80);
  get_message_field(packet.text(), iter, {'\0', '\r', '\n'}, 80);
  const auto actual_route_str = get_message_field(packet.text(), iter, {'\0', '\r', '\n'}, 80);

  EXPECT_TRUE(actual_route_str.starts_with("\004"
                                            "0R"));
}

// As net38: no routing line is added that would make the packet 32760 bytes or
// longer. At 32767, net38's network1 would drop it.
TEST_F(PacketsTest, UpdateRouting_NearLimit) {
  Network net{network_type_t::wwivnet, "My Network", "", 2};
  auto routed = CreatePacket("MYSUB", "Title", "Sysop #1", std::string(32000, 'x'));
  const auto before = routed.nh.length;
  ASSERT_TRUE(routed.UpdateRouting(net));
  const auto line = routed.nh.length - before;

  auto p = CreatePacket("MYSUB", "Title", "Sysop #1", "");
  const auto room = kMaxRoutedPacketLength - line - p.nh.length;
  auto fits = CreatePacket("MYSUB", "Title", "Sysop #1", std::string(room - 1, 'x'));
  EXPECT_TRUE(fits.UpdateRouting(net));
  EXPECT_EQ(kMaxRoutedPacketLength - 1, +fits.nh.length);
  auto full = CreatePacket("MYSUB", "Title", "Sysop #1", std::string(room, 'x'));
  EXPECT_FALSE(full.UpdateRouting(net));
}

TEST_F(PacketsTest, GetMessageField) {
  char raw[] = {'a', '\0', 'b', 'c', '\r', '\n', 'd'};
  std::string text(raw, 7);
  auto iter = text.begin();
  const auto a = get_message_field(text, iter, {'\0', '\r', '\n'}, 80);
  EXPECT_STREQ("a", a.c_str());
  const auto bc = get_message_field(text, iter, {'\0', '\r', '\n'}, 80);
  EXPECT_STREQ("bc", bc.c_str());
  const auto remaining = std::string(iter, text.end());
  EXPECT_STREQ("d", remaining.c_str());
}

TEST_F(PacketsTest, FromPacketText_FromPacketText_NewPost) {
  const std::string s("a\000b\000c\r\nd\r\ne", 11);
  const auto pp = ParsedNetPacketText::FromText(main_type_new_post, s);
  EXPECT_EQ(pp.subtype(), "a");
  EXPECT_EQ(pp.title(), "b");
  EXPECT_EQ(pp.sender(), "c");
  EXPECT_EQ(pp.date(), "d");
  EXPECT_EQ(pp.text(), "e");
}

TEST_F(PacketsTest, FromPacketText_ToPacketText_Email_NotName) {
  const std::string expected("b\000c\r\nd\r\ne", 9);
  ParsedNetPacketText ppt{main_type_email};
  ppt.set_to("a");
  ppt.set_title("b");
  ppt.set_sender("c");
  ppt.set_date("d");
  ppt.set_text("e");

  const auto actual = ParsedNetPacketText::ToPacketText(ppt);
  EXPECT_EQ(expected, actual);
}

TEST_F(PacketsTest, FromPacketText_ToPacketText_EmailName) {
  const std::string expected("a\000b\000c\r\nd\r\ne", 11);
  ParsedNetPacketText ppt{main_type_email_name};
  ppt.set_to("a");
  ppt.set_title("b");
  ppt.set_sender("c");
  ppt.set_date("d");
  ppt.set_text("e");

  const auto actual = ParsedNetPacketText::ToPacketText(ppt);
  EXPECT_EQ(expected, actual);
}

TEST_F(PacketsTest, FromPacketText_Malformed) {
  const std::string s("a", 1);
  const auto pp = ParsedNetPacketText::FromText(main_type_new_post, s);
  EXPECT_EQ(pp.subtype(), "a");
  EXPECT_EQ(pp.title(), "");
  EXPECT_EQ(pp.sender(), "");
  EXPECT_EQ(pp.date(), "");
}

TEST_F(PacketsTest, PacketFileReader_Smoke) {
  const auto net = sdk_helper_.CreateTestNetwork(wwiv::sdk::net::network_type_t::wwivnet);
  const auto path = FilePath(net.dir, LOCAL_NET);
  ASSERT_TRUE(
      write_wwivnet_packet(path, CreatePacket("MYSUB", "Title1", "Sysop #1", "Hello World")));
  ASSERT_TRUE(
      write_wwivnet_packet(path, CreatePacket("MYSUB", "Title2", "Sysop #1", "Hello World")));
  ASSERT_TRUE(
      write_wwivnet_packet(path, CreatePacket("MYSUB", "Title3", "Sysop #1", "Hello World")));

  NetMailFile reader(path, false);
  auto iter = std::begin(reader);
  auto end = std::end(reader);
  ASSERT_NE(iter, end);
  ASSERT_EQ(ParsedNetPacketText::FromNetPacket(*iter++).title(), "Title1");
  ASSERT_NE(iter, end);
  ASSERT_EQ(ParsedNetPacketText::FromNetPacket(*iter++).title(), "Title2");
  ASSERT_NE(iter, end);
  ASSERT_EQ(ParsedNetPacketText::FromNetPacket(*iter++).title(), "Title3");
  ASSERT_EQ(iter, end);

  auto iter2 = std::begin(reader);
  const auto num = std::count_if(iter2, end, [](NetPacket) { return true; });
  EXPECT_EQ(3, num);
}

class FlushBbsInstanceFileTest : public testing::Test {
public:
  std::filesystem::path Path(const std::string& name) const {
    return dir_.TempDir() / "net" / name;
  }

  void Create(const std::string& name, const std::string& contents) {
    dir_.Mkdir("net");
    dir_.CreateTempFile("net/" + name, contents);
  }

  std::string Read(const std::string& name) const { return dir_.ReadFile(Path(name)); }

  wwiv::core::test::FileHelper dir_;
};

TEST_F(FlushBbsInstanceFileTest, RenamesRemoteInstanceFile) {
  Create("p1.001", "remote packet");
  EXPECT_TRUE(flush_bbs_instance_file(Path("p1.001")));
  EXPECT_FALSE(File::Exists(Path("p1.001")));
  EXPECT_EQ("remote packet", Read("p1-b-000.net"));
}

TEST_F(FlushBbsInstanceFileTest, RenamesLocalInstanceFile) {
  Create("p0.042", "local packet");
  EXPECT_TRUE(flush_bbs_instance_file(Path("p0.042")));
  EXPECT_FALSE(File::Exists(Path("p0.042")));
  EXPECT_EQ("local packet", Read("p0-b-000.net"));
  EXPECT_FALSE(File::Exists(Path("p1-b-000.net")));
}

TEST_F(FlushBbsInstanceFileTest, DoesNotOverwriteExistingPendingFile) {
  Create("p1-b-000.net", "earlier packet");
  Create("p1.002", "new packet");
  EXPECT_TRUE(flush_bbs_instance_file(Path("p1.002")));
  EXPECT_EQ("earlier packet", Read("p1-b-000.net"));
  EXPECT_EQ("new packet", Read("p1-b-001.net"));
  EXPECT_FALSE(File::Exists(Path("p1.002")));
}

TEST_F(FlushBbsInstanceFileTest, SuccessiveFlushesUseDistinctNames) {
  Create("p1.001", "first");
  EXPECT_TRUE(flush_bbs_instance_file(Path("p1.001")));
  Create("p1.001", "second");
  EXPECT_TRUE(flush_bbs_instance_file(Path("p1.001")));
  EXPECT_EQ("first", Read("p1-b-000.net"));
  EXPECT_EQ("second", Read("p1-b-001.net"));
}

TEST_F(FlushBbsInstanceFileTest, LeavesNonInstanceFilesAlone) {
  Create("p1.net", "direct");
  EXPECT_FALSE(flush_bbs_instance_file(Path("p1.net")));
  EXPECT_EQ("direct", Read("p1.net"));

  Create("p1.00a", "odd");
  EXPECT_FALSE(flush_bbs_instance_file(Path("p1.00a")));
  EXPECT_TRUE(File::Exists(Path("p1.00a")));

  Create("local.net", "local");
  EXPECT_FALSE(flush_bbs_instance_file(Path("local.net")));
  EXPECT_TRUE(File::Exists(Path("local.net")));
  EXPECT_FALSE(File::Exists(Path("p1-b-000.net")));
}

TEST_F(FlushBbsInstanceFileTest, MissingFileIsNotAnError) {
  dir_.Mkdir("net");
  EXPECT_FALSE(flush_bbs_instance_file(Path("p1.001")));
  EXPECT_FALSE(File::Exists(Path("p1-b-000.net")));
}

TEST_F(FlushBbsInstanceFileTest, PaddedSequenceNumbersSortInWriteOrder) {
  // Flush 12 packets so the sequence numbers pass 9, where unpadded names
  // would sort out of order (p1-b-10.net before p1-b-2.net).
  constexpr int kCount = 12;
  for (int i = 0; i < kCount; i++) {
    Create("p1.001", fmt::format("packet {}", i));
    EXPECT_TRUE(flush_bbs_instance_file(Path("p1.001")));
  }

  // FindFiles and std::set both order names lexicographically.
  std::set<std::string> names;
  for (const auto& e : std::filesystem::directory_iterator(dir_.TempDir() / "net")) {
    names.insert(e.path().filename().string());
  }
  ASSERT_EQ(static_cast<size_t>(kCount), names.size());

  int i = 0;
  for (const auto& name : names) {
    EXPECT_EQ(fmt::format("p1-b-{:03}.net", i), name);
    EXPECT_EQ(fmt::format("packet {}", i), Read(name));
    i++;
  }
}

class RenamePendTest : public FlushBbsInstanceFileTest {};

TEST_F(RenamePendTest, DoesNotOverwriteExistingPendingFile) {
  Create("p1.001", "first");
  rename_pend(dir_.TempDir() / "net", "p1.001", 'c');
  Create("p1.002", "second");
  rename_pend(dir_.TempDir() / "net", "p1.002", 'c');

  EXPECT_EQ("first", Read("p1-c-000.net"));
  EXPECT_EQ("second", Read("p1-c-001.net"));
  EXPECT_FALSE(File::Exists(Path("p1.002")));
}
