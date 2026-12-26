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
#include "sdk/chat_line.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "sdk/sdk_helper.h"

#include "gtest/gtest.h"
#include <string>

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
  send_chat_line(helper.config(), 2, line, 7, 2);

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
