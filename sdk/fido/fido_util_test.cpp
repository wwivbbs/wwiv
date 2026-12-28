/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*            Copyright (C)2016-2022, WWIV Software Services              */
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
#include "core/log.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "core/test/file_helper.h"
#include "fmt/printf.h"
#include "sdk/fido/fido_address.h"
#include "sdk/fido/fido_util.h"
#include "gtest/gtest.h"
#include <ctime>
#include <memory>
#include <string>

using namespace wwiv::core;
using namespace wwiv::strings;
using namespace wwiv::sdk::fido;
using namespace wwiv::sdk::net;

class FidoUtilTest : public testing::Test {
public:
  FidoUtilTest() = default;

protected:
  wwiv::core::test::FileHelper helper_;
  wwiv_to_fido_options opts;

};

TEST_F(FidoUtilTest, PacketName) {
  auto dt = DateTime::now();
  const auto tm = dt.to_tm();
  const auto actual = packet_name(dt);

  const auto expected =
      fmt::sprintf("%2.2d%2.2d%2.2d%2.2d.pkt", tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
  EXPECT_EQ(expected, actual);
}

TEST_F(FidoUtilTest, BundleName_Extension) {
  const FidoAddress source("1:105/6");
  const FidoAddress dest("1:105/42");
  const auto actual = bundle_name(source, dest, "su0");

  EXPECT_EQ("0000ffdc.su0", actual);
}

TEST_F(FidoUtilTest, BundleName_NoExtension) {
  const FidoAddress source("1:105/6");
  const FidoAddress dest("1:105/42");
  const auto actual = bundle_name(source, dest, 1, 3);

  EXPECT_EQ("0000ffdc.mo3", actual);
}

// Bundle names are the 16-bit difference of the net numbers followed by the
// 16-bit difference of the node numbers, each as four hex digits.  A negative
// difference must not be sign-extended to eight digits.
TEST_F(FidoUtilTest, BundleName_NegativeNetDiff) {
  // 109 - 229 = -120 = 0xff88, 568 - 426 = 142 = 0x008e
  const FidoAddress source("1:109/568");
  const FidoAddress dest("1:229/426");

  EXPECT_EQ("ff88008e.sa0", bundle_name(source, dest, "sa0"));
  EXPECT_EQ("ff88008e.sa0", bundle_name(source, dest, 6, 0));
}

TEST_F(FidoUtilTest, BundleName_NegativeNodeDiff) {
  // 229 - 109 = 120 = 0x0078, 426 - 568 = -142 = 0xff72
  const FidoAddress source("1:229/426");
  const FidoAddress dest("1:109/568");

  EXPECT_EQ("0078ff72.sa0", bundle_name(source, dest, "sa0"));
}

TEST_F(FidoUtilTest, BundleName_NegativeNetAndNodeDiff) {
  // 109 - 229 = -120 = 0xff88, 426 - 568 = -142 = 0xff72
  const FidoAddress source("1:109/426");
  const FidoAddress dest("1:229/568");

  EXPECT_EQ("ff88ff72.sa0", bundle_name(source, dest, "sa0"));
}

TEST_F(FidoUtilTest, BundleName_PositiveDiffs) {
  // 229 - 109 = 120 = 0x0078, 568 - 426 = 142 = 0x008e
  const FidoAddress source("1:229/568");
  const FidoAddress dest("1:109/426");

  EXPECT_EQ("0078008e.sa0", bundle_name(source, dest, "sa0"));
}

TEST_F(FidoUtilTest, BundleName_HighNetAndNode) {
  // Net and node numbers above 32767 are stored as negative int16_t values.
  // 100 - 40000 = -39900 = 0x6424, 1 - 50000 = -49999 = 0x3cb1 (16-bit)
  const FidoAddress source("1:100/1");
  const FidoAddress dest("1:40000/50000");

  EXPECT_EQ("64243cb1.sa0", bundle_name(source, dest, "sa0"));
}

TEST_F(FidoUtilTest, BundleName_HighSourceNet) {
  // 40000 - 100 = 39900 = 0x9bdc, which is negative when stored in int16_t.
  const FidoAddress source("1:40000/50000");
  const FidoAddress dest("1:100/1");

  EXPECT_EQ("9bdcc34f.sa0", bundle_name(source, dest, "sa0"));
}

TEST_F(FidoUtilTest, NetNodeNames_HighNetAndNode) {
  // 40000 = 0x9c40, 50000 = 0xc350
  const FidoAddress dest("1:40000/50000");

  EXPECT_EQ("9c40c350.flo", flo_name(dest, fido_bundle_status_t::normal));
  EXPECT_EQ("9c40c350.hlo", control_file_name(dest, fido_bundle_status_t::hold));
  EXPECT_EQ("9c40c350.bsy", net_node_name(dest, "bsy"));
}

TEST_F(FidoUtilTest, DowExtension) {
  EXPECT_EQ("mo0", dow_extension(1, 0));
  EXPECT_EQ("sa9", dow_extension(6, 9));
  EXPECT_EQ("sua", dow_extension(0, 10));
  EXPECT_EQ("suz", dow_extension(0, 35));
}

TEST_F(FidoUtilTest, IsBundleFile) {
  EXPECT_TRUE(is_bundle_file("00000000.su0"));
  EXPECT_FALSE(is_bundle_file("00000000.foo"));
}

TEST_F(FidoUtilTest, ControlFileName) {
  const FidoAddress dest("1:105/42");
  EXPECT_EQ("0069002a.flo", control_file_name(dest, fido_bundle_status_t::normal));
  EXPECT_EQ("0069002a.clo", control_file_name(dest, fido_bundle_status_t::crash));
  EXPECT_EQ("0069002a.dlo", control_file_name(dest, fido_bundle_status_t::direct));
  EXPECT_EQ("0069002a.hlo", control_file_name(dest, fido_bundle_status_t::hold));
}

TEST_F(FidoUtilTest, ToNetNode) {
  EXPECT_EQ("105/42", to_net_node(FidoAddress("1:105/42")));
  EXPECT_EQ("105/42", to_net_node(FidoAddress("105/42")));
}

TEST_F(FidoUtilTest, ToNetNodeZone) {
  EXPECT_EQ("2:105/42", to_zone_net_node(FidoAddress("2:105/42")));
  EXPECT_EQ("1:105/42", to_zone_net_node(FidoAddress("105/42")));
}

TEST_F(FidoUtilTest, FidoToWWIVText_Basic) {
  const std::string fido = "Hello\rWorld\r";
  const std::string wwiv = FidoToWWIVText(fido);
  EXPECT_EQ("Hello\r\nWorld\r\n", wwiv);
}

TEST_F(FidoUtilTest, FidoToWWIVText_BlankLines) {
  const std::string fido = "Hello\r\r\rWorld\r";
  const auto wwiv = FidoToWWIVText(fido);
  EXPECT_EQ("Hello\r\n\r\n\r\nWorld\r\n", wwiv);
}

TEST_F(FidoUtilTest, FidoToWWIVText_SoftCr) {
  const std::string fido = "a\x8d"
                "b\r";
  const auto wwiv = FidoToWWIVText(fido);
  EXPECT_EQ("a\r\nb\r\n", wwiv);
}

TEST_F(FidoUtilTest, FidoToWWIVText_ControlLine) {
  const std::string fido = "\001"
                "PID\rWorld\r";
  const auto wwiv = FidoToWWIVText(fido);
  EXPECT_EQ("\004"
            "0PID\r\nWorld\r\n",
            wwiv);
}

TEST_F(FidoUtilTest, FidoToWWIVText_SeenBy) {
  const std::string fido = "Hello\rSEEN-BY: 1/1\rWorld\r";
  const auto  wwiv = FidoToWWIVText(fido);
  EXPECT_EQ("Hello\r\n\004"
            "0SEEN-BY: 1/1\r\nWorld\r\n",
            wwiv);
}

TEST_F(FidoUtilTest, FidoToWWIVText_ControlLine_DoNotConvert) {
  const std::string fido = "\001"
                "PID\rWorld\r";
  const auto  wwiv = FidoToWWIVText(fido, false);
  EXPECT_EQ("\001"
            "PID\r\nWorld\r\n",
            wwiv);
}

TEST_F(FidoUtilTest, WWIVToFido_Basic) {
  const std::string wwiv = "a\r\nb\r\n";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\rb\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_BlankLines) {
  const std::string wwiv = "a\r\n\r\n\r\nb\r\n";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\r\r\rb\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_MalformedControlLine) {
  const std::string wwiv = "a\r\nb\r\n\004"
                "0Foo:\r\n";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\rb\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_MsgId) {
  const std::string wwiv = "a\r\nb\r\n\004"
                "0MSGID: 1234 5678\r\n";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  // FTN header kludges come before the message body.
  EXPECT_EQ("\001MSGID: 1234 5678\ra\rb\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_SeenBy) {
  const std::string wwiv = "a\r\nb\r\n\004"
                "0SEEN-BY: 1/1\r\n";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\rb\rSEEN-BY: 1/1\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_Reply) {
  const std::string wwiv = "a\r\nb\r\n\004"
                "0REPLY: 1234 5678\r\n";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  // FTN header kludges come before the message body.
  EXPECT_EQ("\001REPLY: 1234 5678\ra\rb\r", fido);
}

// A locally posted message stores ^D0PID: after the sender, date, RE:, and
// BY: lines. The ^A kludges must still come before all of that text.
TEST_F(FidoUtilTest, WWIVToFido_PidAfterByLineMovesToTop) {
  const std::string wwiv = "RE: Something\r\n"
                "BY: Robert Wolfe (1:261/20)\r\n"
                "\004" "0PID: WWIV 5.10.0development\r\n"
                "Hello\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("\001PID: WWIV 5.10.0development\r"
            "RE: Something\r"
            "BY: Robert Wolfe (1:261/20)\r"
            "Hello\r",
            fido);
}

// Kludges keep their relative order, and optional ^D1-^D9 lines stay in the body.
TEST_F(FidoUtilTest, WWIVToFido_KludgeOrderPreserved) {
  const std::string wwiv = "BY: someone\r\n"
                "\004" "0PID: WWIV 5.10\r\n"
                "Body\r\n"
                "\004" "0MSGID: 1:2/3 00aa00bb\r\n"
                "\004" "0REPLY: 1:2/3 00cc00dd\r\n"
                "More\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("\001PID: WWIV 5.10\r"
            "\001MSGID: 1:2/3 00aa00bb\r"
            "\001REPLY: 1:2/3 00cc00dd\r"
            "BY: someone\r"
            "Body\r"
            "More\r",
            fido);
}

// SEEN-BY: stays after the body, and blank lines in the body are kept.
TEST_F(FidoUtilTest, WWIVToFido_SeenByStaysAfterBody) {
  const std::string wwiv = "Hello\r\n"
                "\r\n"
                "\004" "0PID: WWIV 5.10\r\n"
                "World\r\n"
                "\004" "0SEEN-BY: 1/1\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("\001PID: WWIV 5.10\r"
            "Hello\r"
            "\r"
            "World\r"
            "SEEN-BY: 1/1\r",
            fido);
}

// A leading AREA: line stays ahead of the ^A kludges.
TEST_F(FidoUtilTest, WWIVToFido_AreaStaysBeforeKludges) {
  const std::string wwiv = "\004" "0AREA:WWIV\r\n"
                "Hello\r\n"
                "\004" "0MSGID: 1:2/3 00aa00bb\r\n"
                "\004" "0PID: WWIV 5.10\r\n"
                "\004" "0SEEN-BY: 1/1\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("AREA:WWIV\r"
            "\001MSGID: 1:2/3 00aa00bb\r"
            "\001PID: WWIV 5.10\r"
            "Hello\r"
            "SEEN-BY: 1/1\r",
            fido);
}

// A body line that starts with AREA: is not an FTN AREA: line unless it
// leads the text. A leading kludge ends the leading AREA: lines, so the
// body line stays in the body.
TEST_F(FidoUtilTest, WWIVToFido_AreaBodyLineAfterKludgeStaysInBody) {
  const std::string wwiv = "\004" "0PID: WWIV 5.10\r\n"
                "\004" "0MSGID: 1:2/3 00aa00bb\r\n"
                "AREA: 51 is classified\r\n"
                "Hello\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("\001PID: WWIV 5.10\r"
            "\001MSGID: 1:2/3 00aa00bb\r"
            "AREA: 51 is classified\r"
            "Hello\r",
            fido);
}

// ^D0PATH: and ^D0VIA: are trailer kludges, and WWIVToFidoText does not
// export them today. They must never be hoisted ahead of the body, and
// SEEN-BY: stays after the body.
TEST_F(FidoUtilTest, WWIVToFido_PathAndViaNotHoisted) {
  const std::string wwiv = "Hello\r\n"
                "\004" "0PID: WWIV 5.10\r\n"
                "World\r\n"
                "\004" "0SEEN-BY: 1/1\r\n"
                "\004" "0PATH: 1/1\r\n"
                "\004" "0VIA: 1:1/1\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("\001PID: WWIV 5.10\r"
            "Hello\r"
            "World\r"
            "SEEN-BY: 1/1\r",
            fido);
  EXPECT_EQ(std::string::npos, fido.find("PATH:"));
  EXPECT_EQ(std::string::npos, fido.find("VIA:"));
}

TEST_F(FidoUtilTest, WWIVToFido_RemovesControlZ) {
  const std::string wwiv = "a\r\n\x1a";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_RemovesControlZs) {
  const std::string wwiv = "a\r\n\x1a\x1a\x1a\x1a";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_RemovesControlA) {
  const std::string wwiv = "a\r\nb\001\r\n";
  const auto  fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\rb\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_RemovesControlB) {
  const std::string wwiv = "a\r\n\002b\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\rb\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_RemovesHeart) {
  const std::string wwiv = "a\r\n\003""1b\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\rb\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_RemovesHeartAndPipes) {
  const std::string wwiv = "a\r\n\003""1b|#1c|#0\r\n";
  opts.wwiv_heart_color_codes = false;
  opts.wwiv_pipe_color_codes = false;
  opts.allow_any_pipe_codes = false;
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\rbc\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_HeartAtEnd) {
  const std::string wwiv = "a\r\n\003";
  opts.wwiv_heart_color_codes = true;
  opts.wwiv_pipe_color_codes = true;
  opts.allow_any_pipe_codes = true;
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\r\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_PipeAtEnd) {
  const std::string wwiv = "a\r\n|";
  opts.wwiv_heart_color_codes = true;
  opts.wwiv_pipe_color_codes = true;
  opts.allow_any_pipe_codes = true;
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\r|\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_ConvertsHeart) {
  const std::string wwiv = "a\r\n\003""1b\r\n";
  opts.wwiv_heart_color_codes = true;
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\r|11b\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_ConvertsHeartOnly) {
  const std::string wwiv = "\003""1";
  opts.wwiv_heart_color_codes = true;
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("|11\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_ConvertsUserColorPipe) {
  const std::string wwiv = "a\r\n|#1b\r\n";
  opts.wwiv_pipe_color_codes = true;
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\r|11b\r", fido);
}

TEST_F(FidoUtilTest, WWIVToFido_DoesntWhenNotSelected_ConvertsUserColorPipe) {
  const std::string wwiv = "a\r\n|#1b\r\n";
  opts.wwiv_pipe_color_codes = false;
  opts.wwiv_heart_color_codes = true;
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("a\r|#1b\r", fido);
}


TEST_F(FidoUtilTest, MkTime) {
  auto now = time(nullptr);
  auto* tm = localtime(&now);
  const auto rt = mktime(tm);

  EXPECT_EQ(now, rt);
}

TEST_F(FidoUtilTest, RouteThrough) {
  const FidoAddress a("11:1/100");

  EXPECT_TRUE(RoutesThroughAddress(a, "*"));
  EXPECT_TRUE(RoutesThroughAddress(a, "11:*"));
  EXPECT_TRUE(RoutesThroughAddress(a, "11:1/*"));
  EXPECT_TRUE(RoutesThroughAddress(a, "11:1/100"));

  EXPECT_TRUE(RoutesThroughAddress(a, "11:* 1:* 2:* 3:* 4:*"));

  EXPECT_FALSE(RoutesThroughAddress(a, "!*"));
  EXPECT_FALSE(RoutesThroughAddress(a, "12:*"));
  EXPECT_FALSE(RoutesThroughAddress(a, "11:2/*"));
  EXPECT_FALSE(RoutesThroughAddress(a, "11:1/101"));

  EXPECT_FALSE(RoutesThroughAddress(a, "11:* !11:1/100"));
  EXPECT_FALSE(RoutesThroughAddress(a, "11:* 11:1/* !11:1/100"));

  EXPECT_TRUE(RoutesThroughAddress(a, "11:* !11:1/* 11:1/100"));
  EXPECT_TRUE(RoutesThroughAddress(a, "!11:* 11:1/100"));
  EXPECT_TRUE(RoutesThroughAddress(a, "* !11:* 11:1/100"));
  EXPECT_TRUE(RoutesThroughAddress(a, "11:* !11:1/* 11:1/100"));
}


TEST_F(FidoUtilTest, FindRouteAddress) {
  const FidoAddress a("11:1/100");
  const FidoAddress b("12:112/100");
  const FidoAddress a1("1:1/1");
  const FidoAddress a2("2:1/1");
  const FidoAddress a11("11:1/1");
  const FidoAddress a11_other("11:1/1");
  const FidoAddress a12("12:1/1");

  fido_node_config_t c11{};
  c11.routes = "11:*";
  fido_node_config_t c12{};
  c12.routes = "12:*";
  const std::map<FidoAddress, fido_node_config_t> m = {{a11, c11}, {a12, c12}};
  EXPECT_EQ(a11, FindRouteToAddress(a, m).value());
  EXPECT_EQ(a12, FindRouteToAddress(b, m).value());
  EXPECT_FALSE(FindRouteToAddress(a1, m).has_value());
}

class FidoUtilConfigTest : public testing::Test {
public:
  FidoUtilConfigTest() {
    CHECK(files_.Mkdir("bbs"));
    CHECK(files_.Mkdir("bbs/net"));
    const auto root = files_.Dir("bbs");
    config_.reset(new wwiv::sdk::Config(root));
  }

  wwiv::core::test::FileHelper files_;
  std::unique_ptr<wwiv::sdk::Config> config_;
};

TEST_F(FidoUtilConfigTest, ExistsBundle) {
  Network net;
  net.name = "testnet";
  ASSERT_TRUE(files_.Mkdir("bbs/net"));
  net.dir = files_.DirName("bbs/net");

  EXPECT_FALSE(exists_bundle(*config_, net));
  EXPECT_FALSE(exists_bundle(net.dir));

  files_.CreateTempFile("bbs/net/00124567.su0", "x");
  EXPECT_TRUE(exists_bundle(*config_, net));
  EXPECT_TRUE(exists_bundle(net.dir)) << net.dir;
}

TEST_F(FidoUtilTest, GetAddressFromSingleLine) {
  {
    const auto a = get_address_from_single_line("");
    EXPECT_FALSE(a.has_value());
  }

  {
    const auto a = get_address_from_single_line("Not an origin line");
    EXPECT_FALSE(a.has_value());
  }

  {
    const auto a = get_address_from_single_line(" * Origin: Kewl BBS (1:2/3)");
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(1, a->zone());
    EXPECT_EQ(2, a->net());
    EXPECT_EQ(3, a->node());
  }
}

TEST_F(FidoUtilTest, FidoToDaten) {
  const auto t = fido_to_daten("23 Dec 16  20:53:38");
  EXPECT_GT(t, 0u);
}

TEST_F(FidoUtilTest, TzOffsetFromUTC) {
  char s[100];
  auto t = time(nullptr);
  auto* tm = localtime(&t);
  memset(s, 0, sizeof s);
  ASSERT_NE(0UL, strftime(s, sizeof s, "%z", tm));
  
  std::string ss{s};
  if (ss.front() == '+') {
    ss = ss.substr(1);
  }

  EXPECT_EQ(ss, tz_offset_from_utc(DateTime::from_tm(tm)));
}

TEST_F(FidoUtilTest, IsPacketFile) {
  EXPECT_TRUE(is_packet_file("0c386971.pkt"));  
  EXPECT_TRUE(is_packet_file("0000000.pkt"));  
  EXPECT_FALSE(is_packet_file("0c386971.pkts"));  
  EXPECT_FALSE(is_packet_file(""));  
}

TEST_F(FidoUtilTest, FtnBytesWaiting) {
  Network net{};

  net.dir = helper_.TempDir().string();
  net.fido.fido_address = "11:1/211";
  const FidoAddress dest("11:1/100");
  const auto actual = helper_.CreateTempFile("0000006f.su0", std::string(2000, 'X'));
  const auto line = fmt::format("^{}", actual.string());
  auto p = helper_.CreateTempFile("00010064.flo", line);
  const auto bytes_waiting = ftn_bytes_waiting(net, dest);
  EXPECT_EQ(2000, bytes_waiting);
}

TEST_F(FidoUtilTest, FtnBytesWaiting_NonExistant) {
  Network net{};

  net.dir = helper_.TempDir().string();
  net.fido.fido_address = "11:1/211";
  const FidoAddress dest("11:1/100");
  const auto actual = helper_.CreateTempFile("0000006f.su0", std::string(2000, 'X'));
  const auto line = fmt::format("^{}", actual.string());
  auto p = helper_.CreateTempFilePath("00010064.flo");
  const auto bytes_waiting = ftn_bytes_waiting(net, dest);
  EXPECT_EQ(0, bytes_waiting);
}

TEST_F(FidoUtilTest, GetAddressFromOrigin) {
  std::string msg = R"(
this is test #4.

Rushfan

--- Mystic BBS v1.12 A45 2020/02/18 (Windows/64)
 * Origin: My Origin (21:1/2)
SEEN-BY: 1/1 2
)";
  std::replace(msg.begin(), msg.end(), '\n', '\r');

  const auto a = get_address_from_origin(msg);
  EXPECT_EQ(21, a->zone());
  EXPECT_EQ(1, a->net());
  EXPECT_EQ(2, a->node());
}


// Review point 5: a soft wrap marked as a hyphen wrap does not become a CR
// inside the word, and the mark itself is not exported.
TEST_F(FidoUtilTest, WWIVToFido_HyphenWrapJoinsWithoutBreak) {
  const std::string wwiv = "a well-\x03\x06\x01\r\nknown word\r\n";
  EXPECT_EQ("a well-known word\r", WWIVToFidoText(wwiv, opts));
}

// An unmarked soft wrap keeps the CR, even when it ends with a hyphen.
TEST_F(FidoUtilTest, WWIVToFido_UnmarkedSoftWrapKeepsBreak) {
  EXPECT_EQ("both pre-\rand post-war\r", WWIVToFidoText("both pre-\x01\r\nand post-war\r\n", opts));
  EXPECT_EQ("hello\rworld\r", WWIVToFidoText("hello\x01\r\nworld\r\n", opts));
}

// Several wraps: hyphen wrap joined, space wraps still broken.
TEST_F(FidoUtilTest, WWIVToFido_HyphenWrapChain) {
  const std::string wwiv = "an end-to-\x03\x06\x01\r\nend\x01\r\ntest of\r\n";
  EXPECT_EQ("an end-to-end\rtest of\r", WWIVToFidoText(wwiv, opts));
}

// A colored hyphen wrap: the ^C0 reset before the mark is kept as a color.
TEST_F(FidoUtilTest, WWIVToFido_HyphenWrapColored) {
  const std::string wwiv = "\x03" "1well-\x03" "0\x03\x06\x01\r\nknown\r\n";
  const auto fido = WWIVToFidoText(wwiv, opts);
  EXPECT_EQ("well-known\r", fido);
  EXPECT_NE(std::string::npos, fido.find("well-")) << fido;
  EXPECT_NE(std::string::npos, fido.find("known")) << fido;
  EXPECT_EQ(std::string::npos, fido.find('\x06')) << fido;
}

// agy finding 1: a line that is only the soft-wrap marker, or only the
// hyphen-wrap mark and the soft-wrap marker, becomes empty after they are
// removed. Export must not read the first character of that empty line.
TEST_F(FidoUtilTest, WWIVToFido_BareSoftWrapMarkerLine) {
  EXPECT_EQ("a\r\rb\r", WWIVToFidoText("a\r\n\x01\r\nb\r\n", opts));
}

TEST_F(FidoUtilTest, WWIVToFido_BareHyphenMarkLine) {
  EXPECT_EQ("a\rb\r", WWIVToFidoText("a\r\n\x03\x06\x01\r\nb\r\n", opts));
  EXPECT_EQ("well-known\r", WWIVToFidoText("well-\x03\x06\x01\r\n\x03\x06\x01\r\nknown\r\n", opts));
}

// A bare centered-line marker is still stripped, and an empty result is fine.
TEST_F(FidoUtilTest, WWIVToFido_BareCenteredMarkerLine) {
  EXPECT_EQ("\r\r", WWIVToFidoText("\x02\r\n\x02\x01\r\n", opts));
}

// indent_quotes is off by default, so outbound quote lines are unchanged.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_DefaultOff) {
  EXPECT_EQ(0, opts.indent_quotes);
  EXPECT_EQ("WvV> quote\r", WWIVToFidoText("WvV> quote\r\n", opts));
  EXPECT_EQ("> bare quote\r", WWIVToFidoText("> bare quote\r\n", opts));
}

TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_QuoteLines) {
  opts.indent_quotes = 1;
  EXPECT_EQ(" WvV> quote\r", WWIVToFidoText("WvV> quote\r\n", opts));
  EXPECT_EQ(" WvV>> nested\r", WWIVToFidoText("WvV>> nested\r\n", opts));
  EXPECT_EQ(" > bare quote\r", WWIVToFidoText("> bare quote\r\n", opts));
  EXPECT_EQ(" FR> text\r", WWIVToFidoText("FR> text\r\n", opts));
  EXPECT_EQ(" WvV>\r", WWIVToFidoText("WvV>\r\n", opts));
  EXPECT_EQ(" S1> digit initial\r", WWIVToFidoText("S1> digit initial\r\n", opts));
}

// Lines that already start with a space must not be indented again.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_AlreadyIndented) {
  opts.indent_quotes = 1;
  EXPECT_EQ(" WvV> quote\r", WWIVToFidoText(" WvV> quote\r\n", opts));
  EXPECT_EQ("  > quote\r", WWIVToFidoText("  > quote\r\n", opts));
}

// indent_quotes == 2 prepends two spaces.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_TwoSpaces) {
  opts.indent_quotes = 2;
  EXPECT_EQ("  WvV> quote\r", WWIVToFidoText("WvV> quote\r\n", opts));
  EXPECT_EQ("  WvV>> nested\r", WWIVToFidoText("WvV>> nested\r\n", opts));
  EXPECT_EQ("  > bare quote\r", WWIVToFidoText("> bare quote\r\n", opts));
  // Lines that already start with a space are left alone, even with 2.
  EXPECT_EQ(" WvV> quote\r", WWIVToFidoText(" WvV> quote\r\n", opts));
  // Non-quote lines are untouched.
  EXPECT_EQ("Hello there\r", WWIVToFidoText("Hello there\r\n", opts));
}

// Values outside 0-2 are clamped: above 2 acts like 2, below 0 acts like off.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_ClampedOutOfRange) {
  opts.indent_quotes = 5;
  EXPECT_EQ("  WvV> quote\r", WWIVToFidoText("WvV> quote\r\n", opts));
  opts.indent_quotes = -1;
  EXPECT_EQ("WvV> quote\r", WWIVToFidoText("WvV> quote\r\n", opts));
  opts.indent_quotes = 0;
  EXPECT_EQ("WvV> quote\r", WWIVToFidoText("WvV> quote\r\n", opts));
}

// Color codes are stripped first, then the quote check sees the plain line.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_StrippedPipeColors) {
  opts.indent_quotes = 1;
  opts.allow_any_pipe_codes = false;
  EXPECT_EQ(" WvV> Your quotes are still bad.\r",
            WWIVToFidoText("|11WvV|09> |10Your quotes are still bad.|07\r\n", opts));
}

TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_StrippedHeartColors) {
  opts.indent_quotes = 1;
  opts.allow_any_pipe_codes = false;
  const std::string wwiv = "\003""3WvV\003" "1> \003" "2Quoted text\003" "7\r\n";
  EXPECT_EQ(" WvV> Quoted text\r", WWIVToFidoText(wwiv, opts));
}

// When pipe codes are allowed, a colored quote is still recognized, and the
// leading space goes before the first color code.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_KeptPipeColors) {
  opts.indent_quotes = 1;
  opts.allow_any_pipe_codes = true;
  EXPECT_EQ(" |11WvV|09> |10Your quotes are still bad.|07\r",
            WWIVToFidoText("|11WvV|09> |10Your quotes are still bad.|07\r\n", opts));
}

TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_NonQuoteLinesUntouched) {
  opts.indent_quotes = 1;
  const std::string wwiv =
      "Hello there\r\n"
      "\r\n"
      "x > 5 is not a quote\r\n"
      "ABCDE> five initials\r\n"
      "WvV> quote\r\n"
      "---\r\n"
      " * Origin: Double Dare BBS (1:3634/12)\r\n"
      "SEEN-BY: 3634/12\r\n";
  EXPECT_EQ("Hello there\r"
            "\r"
            "x > 5 is not a quote\r"
            "ABCDE> five initials\r"
            " WvV> quote\r"
            "---\r"
            " * Origin: Double Dare BBS (1:3634/12)\r"
            "SEEN-BY: 3634/12\r",
            WWIVToFidoText(wwiv, opts));
}

TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_KludgesUntouched) {
  opts.indent_quotes = 1;
  const std::string wwiv = "\004" "0MSGID: 1:3634/12 12345678\r\n"
                           "\004" "0REPLY: 1:153/757 87654321\r\n"
                           "\004" "0PID: WWIV 5.10\r\n"
                           "WvV> quote\r\n";
  EXPECT_EQ("\001MSGID: 1:3634/12 12345678\r"
            "\001REPLY: 1:153/757 87654321\r"
            "\001PID: WWIV 5.10\r"
            " WvV> quote\r",
            WWIVToFidoText(wwiv, opts));
}

// ^D0 lines that are not known kludges are dropped, and known kludges are
// written before quote handling, so neither can be indented.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_ControlD0LinesNotIndented) {
  opts.indent_quotes = 1;
  const std::string wwiv = "\004" "0A>B\r\n"
                           "\004" "0>test\r\n"
                           "\004" "0MSGID: 1:3634/12 12345678\r\n"
                           "WvV> quote\r\n";
  EXPECT_EQ("\001MSGID: 1:3634/12 12345678\r"
            " WvV> quote\r",
            WWIVToFidoText(wwiv, opts));
}

// Included ^D1-^D9 lines reach the body with the ^D and digit stripped, so a
// control line whose text looks like a quote must still not be indented.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_OptionalControlLinesNotIndented) {
  opts.indent_quotes = 1;
  const std::string wwiv = "\004" "1A>B\r\n"
                           "\004" "2>test\r\n"
                           "\004" "3WvV> quote\r\n"
                           "WvV> quote\r\n";
  EXPECT_EQ("A>B\r"
            ">test\r"
            "WvV> quote\r"
            " WvV> quote\r",
            WWIVToFidoText(wwiv, opts));
}

// Comparisons such as >= and >>= are not quotes.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_ComparisonsNotQuotes) {
  opts.indent_quotes = 1;
  EXPECT_EQ(">= 10\r", WWIVToFidoText(">= 10\r\n", opts));
  EXPECT_EQ("x>=10\r", WWIVToFidoText("x>=10\r\n", opts));
  EXPECT_EQ(">>= 2\r", WWIVToFidoText(">>= 2\r\n", opts));
  EXPECT_EQ(" > ok\r", WWIVToFidoText("> ok\r\n", opts));
}

// With 2 spaces, stripped colors, control lines, and comparisons behave as with 1.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_TwoSpacesEdgeCases) {
  opts.indent_quotes = 2;
  opts.allow_any_pipe_codes = false;
  EXPECT_EQ("  WvV> Your quotes are still bad.\r",
            WWIVToFidoText("|11WvV|09> |10Your quotes are still bad.|07\r\n", opts));
  opts.allow_any_pipe_codes = true;
  EXPECT_EQ("  |11WvV|09> |10Your quotes are still bad.|07\r",
            WWIVToFidoText("|11WvV|09> |10Your quotes are still bad.|07\r\n", opts));
  EXPECT_EQ("A>B\r  WvV> quote\r", WWIVToFidoText("\004" "1A>B\r\nWvV> quote\r\n", opts));
  EXPECT_EQ(">= 10\r", WWIVToFidoText(">= 10\r\n", opts));
  EXPECT_EQ(">>= 2\r", WWIVToFidoText(">>= 2\r\n", opts));
}

// Review: a hyphen-wrapped continuation is joined to the previous line, so it
// is not the start of a line and must not be indented, even if it looks like
// a quote.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_HyphenWrapContinuationNotIndented) {
  opts.indent_quotes = 1;
  EXPECT_EQ("use <my-tag> here\r",
            WWIVToFidoText("use <my-\x03\x06\x01\r\ntag> here\r\n", opts));
  opts.indent_quotes = 2;
  EXPECT_EQ("use <my-tag> here\r",
            WWIVToFidoText("use <my-\x03\x06\x01\r\ntag> here\r\n", opts));
  // A continuation that itself hyphen-wraps keeps the next line joined too.
  EXPECT_EQ("a my-tag>more end\r",
            WWIVToFidoText("a my-\x03\x06\x01\r\ntag>\x03\x06\x01\r\nmore end\r\n", opts));
  // The line after the joined word is a real line start again.
  EXPECT_EQ("use <my-tag> here\r  WvV> quote\r",
            WWIVToFidoText("use <my-\x03\x06\x01\r\ntag> here\r\nWvV> quote\r\n", opts));
}

// An unmarked soft wrap still ends the line, so the next line is indented.
TEST_F(FidoUtilTest, WWIVToFido_IndentQuotes_UnmarkedSoftWrapNextLineIndented) {
  opts.indent_quotes = 1;
  EXPECT_EQ("hello\r WvV> quote\r", WWIVToFidoText("hello\x01\r\nWvV> quote\r\n", opts));
}
