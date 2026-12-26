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
#include "sdk/chat_line.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "sdk/names.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include "gtest/gtest.h"
#include <chrono>
#include <filesystem>
#include <string>

using namespace wwiv::common;
using wwiv::os::sleep_for;
using namespace wwiv::sdk;
using namespace wwiv::strings;

class InstanceMessageTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    helper.config().max_users(10);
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
    EXPECT_TRUE(
        send_instance_string(*a()->config(), type, helper.sess().instance_number(), 1, 3, text_));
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

  std::string text_{"hello"};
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

// It arrived as the caller left chat.
TEST_F(InstanceMessageTest, Chat_OnlyWhispersOutsideTheChatroom) {
  text_ = chat_line_to_json({chat_line_type_t::message, 1, "Rob", chat_source_t::irc, "hello"});
  EXPECT_EQ("", Show(instance_message_type_t::chat));
  text_ = chat_line_to_json({chat_line_type_t::whisper, 1, "Alice", chat_source_t::local, "psst"});
  const auto out = Show(instance_message_type_t::chat);
  EXPECT_NE(std::string::npos, out.find("Alice #1 (3)> psst")) << out;
}

TEST_F(InstanceMessageTest, Handler_GetsTheMessages) {
  std::string got;
  set_inst_msg_handler([&](const instance_message_t& m) { got = m.message; });
  const auto out = Show(instance_message_type_t::user);
  set_inst_msg_handler({});
  EXPECT_EQ("", out);
  EXPECT_EQ("hello", got);
}

class SysopEditTest : public InstanceMessageTest {
protected:
  void SetUp() override {
    InstanceMessageTest::SetUp();
    // Merging an edit rebuilds the caller's sub and dir lists.
    a()->init_message_areas_for_test();
    a()->init_file_areas_for_test();
    a()->init_conferences_for_test();
    User u{};
    u.set_name("ALICE");
    u.password("OLDPASS");
    u.sl(10);
    ASSERT_TRUE(a()->users()->writeuser(u, 1));
    helper.sess().user_num(1);
    ASSERT_TRUE(a()->ReadCurrentUser());
    // Puts Alice online on this node in instance.dat.
    instancerec ir{};
    ir.number = static_cast<int16_t>(helper.sess().instance_number());
    ir.user = 1;
    ir.flags = INST_FLAGS_ONLINE;
    ASSERT_TRUE(a()->instances().upsert(ir.number, ir));
  }
};

TEST_F(SysopEditTest, WriteCurrentUser_KeepsBothChanges) {
  const auto before = a()->users()->readuser(1).value();
  auto after = before;
  after.sl(50);

  // Alice has changed her password, but it isn't on disk yet.
  a()->user()->password("NEWPASS");
  a()->user()->logons(7);
  ASSERT_TRUE(a()->users()->save_sysop_edits(1, before, after));
  ASSERT_TRUE(a()->WriteCurrentUser());

  const auto disk = a()->users()->readuser(1).value();
  EXPECT_EQ(50, disk.sl());
  EXPECT_EQ("NEWPASS", disk.password());
  EXPECT_EQ(7, disk.logons());
}

// As when a new user is deleted for not leaving feedback, before logging off.
TEST_F(SysopEditTest, DeletedDuringSession_StaysDeleted) {
  a()->users()->delete_user(1);
  ASSERT_TRUE(a()->WriteCurrentUser());
  EXPECT_TRUE(a()->users()->readuser(1)->deleted());
}

TEST_F(SysopEditTest, Signal_AppliesTheNewSl) {
  const auto before = a()->users()->readuser(1).value();
  auto after = before;
  after.sl(50);
  ASSERT_TRUE(a()->users()->save_sysop_edits(1, before, after));

  setiia(std::chrono::milliseconds(1));
  sleep_for(std::chrono::milliseconds(5));
  process_inst_msgs();
  setiia(std::chrono::milliseconds(0));

  EXPECT_EQ(50, a()->user()->sl());
  EXPECT_EQ(50, helper.sess().effective_sl());
}
