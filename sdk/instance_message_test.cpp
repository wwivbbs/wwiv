/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2007-2022, WWIV Software Services               */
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

#include "sdk/instance_message.h"
#include "core/file.h"
#include "core/textfile.h"
#include "sdk/sdk_helper.h"

#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;

class InstanceMessageTest : public testing::Test {
public:
  InstanceMessageTest() {}

  SdkHelper helper;
};

TEST_F(InstanceMessageTest, Smoke) {
  send_instance_string(helper.config(), instance_message_type_t::user, 2, 1, 1, "test");
  const auto im2 = read_all_instance_messages(helper.config(), 2);
  EXPECT_EQ(1u, im2.size());
  EXPECT_EQ("test", im2.front().message);

  const auto im1 = read_all_instance_messages(helper.config(), 1);
  EXPECT_TRUE(im1.empty());
}

// They used to be read as msg0, msg1, msg10, msg11, msg2...
TEST_F(InstanceMessageTest, KeepsTheirOrder) {
  for (auto i = 0; i < 25; i++) {
    ASSERT_TRUE(send_instance_string(helper.config(), instance_message_type_t::user, 2, 1, 1,
                                     std::to_string(i)));
  }
  const auto m = read_all_instance_messages(helper.config(), 2);
  ASSERT_EQ(25u, m.size());
  for (auto i = 0; i < 25; i++) {
    EXPECT_EQ(std::to_string(i), m.at(i).message);
  }
}

TEST_F(InstanceMessageTest, Limit_LeavesTheRest) {
  for (const auto* s : {"a", "b", "c"}) {
    ASSERT_TRUE(
        send_instance_string(helper.config(), instance_message_type_t::user, 2, 1, 1, s));
  }
  EXPECT_EQ(2u, read_all_instance_messages(helper.config(), 2, 2).size());
  const auto rest = read_all_instance_messages(helper.config(), 2);
  ASSERT_EQ(1u, rest.size());
  EXPECT_EQ("c", rest.front().message);
}

TEST_F(InstanceMessageTest, SkipsWhatItCantParse) {
  {
    TextFile f(FilePath(helper.config().scratch_dir(2), "msg0.json"), "wt");
    f.Write("{ \"message_type\": ");
  }
  ASSERT_TRUE(
      send_instance_string(helper.config(), instance_message_type_t::user, 2, 1, 1, "test"));
  const auto m = read_all_instance_messages(helper.config(), 2);
  ASSERT_EQ(1u, m.size());
  EXPECT_EQ("test", m.front().message);
}
