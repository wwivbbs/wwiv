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
#include "core/file.h"
#include "core/inifile.h"
#include "core/textfile.h"
#include "sdk/chat_line.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "sdk/sdk_helper.h"

#include "gtest/gtest.h"
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;

TEST(ChatLineTest, Json_RoundTrip) {
  // The text is CP437, and may have quotes.
  const chat_line_t line{chat_line_type_t::action, 12345, "Rob", chat_source_t::remote_bbs,
                         "Rob says \"caf\x82\" \\ {x}"};
  const auto json = chat_line_to_json(line);
  EXPECT_EQ(std::string::npos, json.find('\n')) << json;
  const auto got = chat_line_from_json(json);
  ASSERT_TRUE(got.has_value());
  EXPECT_EQ(line, *got);
}

TEST(ChatLineTest, Json_Bad) {
  EXPECT_FALSE(chat_line_from_json("").has_value());
  EXPECT_FALSE(chat_line_from_json("hello").has_value());
}

TEST(ChatLineTest, SendChatLine) {
  SdkHelper helper;
  const auto add = [&](int node, int loc, int flags) {
    instancerec ir{};
    ir.number = static_cast<int16_t>(node);
    ir.user = static_cast<int16_t>(node);
    ir.loc = static_cast<uint16_t>(loc);
    ir.flags = static_cast<uint16_t>(flags);
    Instances instances(helper.config());
    ASSERT_TRUE(instances.upsert(node, ir));
  };
  add(1, INST_LOC_CH2, INST_FLAGS_ONLINE);
  add(2, INST_LOC_CH2, INST_FLAGS_ONLINE);
  add(3, INST_LOC_CH1, INST_FLAGS_ONLINE);
  add(4, INST_LOC_CH2, INST_FLAGS_NONE);
  const chat_line_t line{chat_line_type_t::message, 1, "Rob", chat_source_t::local, "hi"};
  send_chat_line(helper.config(), 2, line, 0, 7, 2);

  const auto m = read_all_instance_messages(helper.config(), 1);
  ASSERT_EQ(1u, m.size());
  EXPECT_EQ(instance_message_type_t::chat, m.front().message_type);
  EXPECT_EQ(7, m.front().from_user);
  EXPECT_EQ(2, m.front().from_instance);
  EXPECT_EQ(line, chat_line_from_json(m.front().message));
  for (const auto node : {2, 3, 4}) {
    EXPECT_TRUE(read_all_instance_messages(helper.config(), node).empty()) << node;
  }
}

class ChatHistoryTest : public testing::Test {
protected:
  void Send(const std::string& text, int keep, chat_line_type_t type = chat_line_type_t::message) {
    send_chat_line(helper.config(), 2, {type, 1, "Rob", chat_source_t::local, text}, keep);
  }

  std::vector<std::string> History(int max) {
    std::vector<std::string> out;
    for (const auto& line : read_chat_history(helper.config(), 2, max)) {
      out.push_back(line.text);
    }
    return out;
  }

  typedef std::vector<std::string> Lines;
  SdkHelper helper;
};

TEST_F(ChatHistoryTest, None) { EXPECT_TRUE(History(10).empty()); }

TEST_F(ChatHistoryTest, LastLines) {
  Send("a", 10);
  Send("b\nc", 10);
  Send("d", 10, chat_line_type_t::action);
  EXPECT_EQ((Lines{"a", "b\nc", "d"}), History(10));
  EXPECT_EQ((Lines{"a", "b\nc", "d"}), History(3));
  EXPECT_EQ((Lines{"b\nc", "d"}), History(2));
  EXPECT_TRUE(History(0).empty());
  EXPECT_TRUE(read_chat_history(helper.config(), 1, 10).empty());
}

TEST_F(ChatHistoryTest, LongLine) {
  // Each quote is two characters in the file.
  const std::string text(5000, '"');
  Send("a", 10);
  Send(text, 10);
  EXPECT_EQ(Lines{text}, History(1));
  EXPECT_EQ((Lines{"a", text}), History(2));
}

TEST_F(ChatHistoryTest, KeepsTheLastOnes) {
  for (auto i = 1; i <= 25; i++) {
    Send(std::to_string(i), 3);
  }
  const auto all = History(100);
  EXPECT_GE(all.size(), 3u);
  EXPECT_LT(all.size(), 6u);
  EXPECT_EQ("25", all.back());
  EXPECT_EQ((Lines{"23", "24", "25"}), History(3));
}

TEST_F(ChatHistoryTest, KeepsOne) {
  Send("a", 1);
  Send("b", 1);
  EXPECT_EQ(Lines{"b"}, History(10));
}

TEST_F(ChatHistoryTest, NotKept) {
  Send("off", 0);
  Send("Rob joined", 10, chat_line_type_t::notice);
  {
    TextFile f(chat_channel_lock_file(helper.config().root_directory(), 2), "wt");
    f.Write("x");
  }
  Send("secret", 10);
  EXPECT_TRUE(History(10).empty());
}

TEST_F(ChatHistoryTest, SkipsWhatItCantRead) {
  Send("a", 10);
  {
    TextFile f(chat_history_file(helper.config(), 2), "at");
    f.Write("{ \"type\": \n");
  }
  Send("b", 10);
  EXPECT_EQ((Lines{"a", "b"}), History(10));
}

TEST_F(ChatHistoryTest, Lines) {
  const auto path = FilePath(helper.config().root_directory(), "chat.ini");
  const auto lines = [&](const std::string& ini, int channel) {
    {
      TextFile f(path, "wt");
      f.Write("[CHAT]\n" + ini);
    }
    return chat_history_lines(IniFile(path, "CHAT"), channel);
  };
  EXPECT_EQ(200, lines("", 1));
  EXPECT_EQ(50, lines("HISTORY_LINES = 50\nCH2G = 0\n", 1));
  EXPECT_EQ(0, lines("HISTORY_LINES = 50\nCH2G = 0\n", 2));
  EXPECT_EQ(0, lines("HISTORY_LINES = -5\n", 1));
}
