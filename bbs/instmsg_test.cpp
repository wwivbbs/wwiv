/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services              */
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
#include "bbs/instmsg.h"

#include "bbs/bbs_helper.h"
#include "common/output.h"
#include "core/os.h"
#include "core/strings.h"
#include "sdk/instance_message.h"
#include "sdk/names.h"

#include "gtest/gtest.h"
#include <chrono>
#include <filesystem>
#include <string>

using namespace wwiv::common;
using namespace wwiv::sdk;
using namespace wwiv::strings;

class InstanceMessageTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    helper.config().raw_config().userreclen = sizeof(userrec);
    a()->config()->scratch_format("scratch%n");
    a()->init_status_and_instances_for_test();
    a()->init_users_for_test();
    ASSERT_TRUE(a()->names()->Add("ALICE", 1));
    helper.sess().SetUserOnline(true);
    const auto scratch = a()->config()->scratch_dir(helper.sess().instance_number());
    std::filesystem::create_directories(scratch);
    helper.sess().dirs(Dirs(scratch, scratch, scratch, scratch, scratch));
  }

  // What the caller sees when Alice, on node 3, sends a message of type.
  std::string Show(instance_message_type_t type) {
    EXPECT_TRUE(send_instance_string(*a()->config(), type, helper.sess().instance_number(), 1, 3,
                                     "hello"));
    setiia(std::chrono::milliseconds(1));
    bout.flush();
    helper.io()->captured();
    // It does nothing if it's less than that since the last time.
    wwiv::os::sleep_for(std::chrono::milliseconds(5));
    process_inst_msgs();
    EXPECT_TRUE(
        read_all_instance_messages(*a()->config(), helper.sess().instance_number()).empty());
    bout.flush();
    setiia(std::chrono::milliseconds(0));
    return stripcolors(helper.io()->captured());
  }

  BbsHelper helper;
};

// These were the wrong way around.
TEST_F(InstanceMessageTest, FromUser_ShowsTheSender) {
  const auto out = Show(instance_message_type_t::user);
  EXPECT_NE(std::string::npos, out.find("Alice #1 (3)> hello")) << out;
  EXPECT_EQ(std::string::npos, out.find("SYSTEM ANNOUNCEMENT")) << out;
}

TEST_F(InstanceMessageTest, System_IsAnAnnouncement) {
  const auto out = Show(instance_message_type_t::system);
  EXPECT_NE(std::string::npos, out.find("[SYSTEM ANNOUNCEMENT] > hello")) << out;
  EXPECT_EQ(std::string::npos, out.find("Alice")) << out;
}

// Anyone may have written it, so it's never shown as if the BBS says it.
TEST_F(InstanceMessageTest, Irc_OnlyInTheChatroom) {
  EXPECT_EQ("", Show(instance_message_type_t::irc));
  helper.sess().in_chatroom(true);
  const auto out = Show(instance_message_type_t::irc);
  EXPECT_NE(std::string::npos, out.find("hello")) << out;
  EXPECT_EQ(std::string::npos, out.find("SYSTEM ANNOUNCEMENT")) << out;
}
