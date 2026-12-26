/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */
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
#include "gtest/gtest.h"

#include "core/inifile.h"
#include "core/textfile.h"
#include "sdk/irc_bridge.h"
#include "sdk/sdk_helper.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;

class IrcBridgeTest : public testing::Test {
public:
  irc_bridge_config_t LoadConfig(const std::string& section) {
    const auto path = helper.files().CreateTempFile("chat.ini", section);
    return load_irc_bridge_config(IniFile(path, "IRC"));
  }

  SdkHelper helper;
};

TEST_F(IrcBridgeTest, Config) {
  const auto c = LoadConfig("[IRC]\r\nENABLED = Y\r\nCHAT_CHANNEL = 2\r\nCHANNEL = #wwiv\r\n");
  EXPECT_TRUE(c.enabled);
  EXPECT_EQ(2, c.chat_channel);
  EXPECT_EQ("#wwiv", c.irc_channel);
}

TEST_F(IrcBridgeTest, Config_Server) {
  auto c = LoadConfig("[IRC]\r\nSERVER = irc.example.com\r\n");
  EXPECT_EQ("irc.example.com", c.server);
  EXPECT_EQ(6697, c.port);
  EXPECT_TRUE(c.tls);
  c = LoadConfig("[IRC]\r\nPORT = 6667\r\nTLS = N\r\nNICK = MyBBS\r\n"
                 "CERT_FINGERPRINT = AB:cd:01\r\n");
  EXPECT_EQ(6667, c.port);
  EXPECT_FALSE(c.tls);
  EXPECT_EQ("MyBBS", c.nick);
  EXPECT_EQ("abcd01", c.cert_fingerprint);
}

TEST_F(IrcBridgeTest, Config_OffUnlessComplete) {
  EXPECT_FALSE(LoadConfig("[CHAT]\r\nCH1A = x\r\n").enabled);
  EXPECT_FALSE(LoadConfig("[IRC]\r\nCHAT_CHANNEL = 2\r\nCHANNEL = #wwiv\r\n").enabled);
  EXPECT_FALSE(LoadConfig("[IRC]\r\nENABLED = Y\r\nCHANNEL = #wwiv\r\n").enabled);
  EXPECT_FALSE(
      LoadConfig("[IRC]\r\nENABLED = Y\r\nCHAT_CHANNEL = 101\r\nCHANNEL = #wwiv\r\n").enabled);
  EXPECT_FALSE(LoadConfig("[IRC]\r\nENABLED = Y\r\nCHAT_CHANNEL = 2\r\n").enabled);
}

TEST_F(IrcBridgeTest, Status) {
  EXPECT_FALSE(load_irc_bridge_status(helper.config()).connected);
  ASSERT_TRUE(save_irc_bridge_status(helper.config(), {true, daten_t_now(), {"old"}}));
  // Replaces the one before. Nicks may have pipes in them.
  ASSERT_TRUE(save_irc_bridge_status(helper.config(), {true, daten_t_now(), {"rob", "a|{b}"}}));
  const auto s = load_irc_bridge_status(helper.config());
  EXPECT_TRUE(s.connected);
  EXPECT_EQ((std::vector<std::string>{"rob", "a\xB3{b}"}), s.nicks);
}

TEST_F(IrcBridgeTest, Status_CantReplace) {
  // A directory that isn't empty can't be replaced by a file.
  std::filesystem::create_directories(irc_bridge_directory(helper.config()) / "status.json" / "x");
  EXPECT_FALSE(save_irc_bridge_status(helper.config(), {true, daten_t_now(), {}}));
}

TEST_F(IrcBridgeTest, Status_TooOld) {
  ASSERT_TRUE(save_irc_bridge_status(helper.config(), {true, daten_t_now() - 300, {"rob"}}));
  const auto s = load_irc_bridge_status(helper.config());
  EXPECT_FALSE(s.connected);
  EXPECT_TRUE(s.nicks.empty());
}

TEST_F(IrcBridgeTest, LinesForIrc) {
  EXPECT_TRUE(read_lines_for_irc(helper.config()).empty());
  const auto send = [&](chat_line_type_t type, const std::string& from, const std::string& text) {
    return send_to_irc_bridge(helper.config(), 1, 1, {type, 1, from, chat_source_t::local, text});
  };
  ASSERT_TRUE(send(chat_line_type_t::message, "|#1Rob", "|#9caf\x82"));
  ASSERT_TRUE(send(chat_line_type_t::message, "Rob\r\n", "t\nwo"));
  ASSERT_TRUE(send(chat_line_type_t::action, "Rob", "Rob waves"));
  ASSERT_TRUE(send(chat_line_type_t::action, "Rob", "There goes Rob"));
  EXPECT_EQ((std::vector<irc_line_t>{{"<Rob> ", "caf\xc3\xa9"},
                                     {"<Rob> ", "two"},
                                     {"* Rob ", "waves"},
                                     {"* ", "There goes Rob"}}),
            read_lines_for_irc(helper.config()));
  EXPECT_TRUE(read_lines_for_irc(helper.config()).empty());
}

// A line break would let a caller send their own commands to the IRC server.
TEST_F(IrcBridgeTest, BbsTextToIrc_NoControls) {
  EXPECT_EQ("hiQUIT :x", bbs_text_to_irc("hi\r\nQUIT :x"));
  EXPECT_EQ("hi", bbs_text_to_irc("\x03" "1hi\x01\a"));
}

TEST_F(IrcBridgeTest, IrcTextToBbs) {
  EXPECT_EQ("hello", irc_text_to_bbs("hello"));
  EXPECT_EQ("caf\x82", irc_text_to_bbs("caf\xc3\xa9"));
  EXPECT_EQ("a?b", irc_text_to_bbs("a\xff" "b"));
}

TEST_F(IrcBridgeTest, IrcTextToBbs_NoWwivCodes) {
  EXPECT_EQ("\xB3@N", irc_text_to_bbs("|@N"));
  EXPECT_EQ("\xB3{user.name}", irc_text_to_bbs("|{user.name}"));
  EXPECT_EQ("\xB3\xB3#1", irc_text_to_bbs("||#1"));
  EXPECT_EQ("1x", irc_text_to_bbs("\x0f" "1x"));
  EXPECT_EQ("[2Jx", irc_text_to_bbs("\x1b[2Jx\r\n"));
}

TEST_F(IrcBridgeTest, IrcTextToBbs_NoFormatting) {
  EXPECT_EQ("bold and red", irc_text_to_bbs("\x02" "bold\x02 and \x03" "04red\x03"));
  EXPECT_EQ("text", irc_text_to_bbs("\x03" "4,12text"));
  EXPECT_EQ("123", irc_text_to_bbs("\x03" "04123"));
  EXPECT_EQ(",text", irc_text_to_bbs("\x03" "4,text"));
  EXPECT_EQ("text", irc_text_to_bbs("\x04" "ff0000text"));
}
