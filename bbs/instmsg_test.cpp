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
#include "common/exceptions.h"
#include "common/output.h"
#include "core/strings.h"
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
    EXPECT_TRUE(send_instance_string(*a()->config(), type, helper.sess().instance_number(), 1, 3,
                                     "hello"));
    setiia(std::chrono::milliseconds(1));
    bout.flush();
    helper.io()->captured();
    process_inst_msgs();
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

  EXPECT_EQ(50, helper.sess().effective_sl());
  const auto disk = a()->users()->readuser(1).value();
  EXPECT_EQ(50, disk.sl());
  EXPECT_EQ("NEWPASS", disk.password());
  EXPECT_EQ(7, disk.logons());
}

// A user's record is read at login, before the node is marked online, so an
// edit made then isn't signalled.
TEST_F(SysopEditTest, WriteCurrentUser_MergesWithoutASignal) {
  auto disk = a()->users()->readuser(1).value();
  disk.sl(50);
  ASSERT_TRUE(a()->users()->writeuser(disk, 1));

  ASSERT_TRUE(a()->WriteCurrentUser());

  EXPECT_EQ(50, a()->users()->readuser(1)->sl());
}

TEST_F(SysopEditTest, Merge_KeepsTemporarySysopUnlessSlChanged) {
  helper.sess().effective_sl(255);
  auto disk = a()->users()->readuser(1).value();
  disk.note("A note");
  ASSERT_TRUE(a()->users()->writeuser(disk, 1));
  a()->MergeSysopEdits();
  EXPECT_EQ("A note", a()->user()->note());
  EXPECT_EQ(255, helper.sess().effective_sl());

  disk.sl(20);
  ASSERT_TRUE(a()->users()->writeuser(disk, 1));
  a()->MergeSysopEdits();
  EXPECT_EQ(20, helper.sess().effective_sl());
}

TEST_F(SysopEditTest, Renamed_IsNotDeleted) {
  auto disk = a()->users()->readuser(1).value();
  disk.set_name("ALICIA");
  ASSERT_TRUE(a()->users()->writeuser(disk, 1));

  EXPECT_TRUE(a()->WriteCurrentUser());
  EXPECT_FALSE(a()->current_user_deleted());
  EXPECT_EQ("ALICIA", a()->user()->name());
}

TEST_F(SysopEditTest, DeletedWhileOnline_StaysDeletedAndHangsUp) {
  a()->users()->delete_user(1);

  EXPECT_FALSE(a()->WriteCurrentUser());

  EXPECT_TRUE(a()->users()->readuser(1)->deleted());
  EXPECT_THROW(a()->CheckForHangup(), hangup_error);
  EXPECT_TRUE(helper.sess().hangup());
}

TEST_F(SysopEditTest, DeletedWhileOnline_LeavesTheNextOwnerAlone) {
  a()->user()->logons(7);
  ASSERT_TRUE(a()->WriteCurrentUser());

  User bob{};
  bob.set_name("BOB");
  bob.sl(20);
  ASSERT_TRUE(a()->users()->writeuser(bob, 1));

  EXPECT_FALSE(a()->WriteCurrentUser());
  EXPECT_FALSE(a()->ReadCurrentUser());
  EXPECT_EQ("ALICE", a()->user()->name());
  EXPECT_EQ("BOB", a()->users()->readuser(1)->name());

  // The next caller on this node can be the new user.
  a()->clear_current_user_deleted();
  EXPECT_TRUE(a()->ReadCurrentUser());
  EXPECT_EQ("BOB", a()->user()->name());
}
