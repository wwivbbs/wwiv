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
#include "sdk/usermanager.h"

#include "core/file.h"
#include "sdk/config.h"
#include "sdk/instance.h"
#include "sdk/names.h"
#include "sdk/sdk_helper.h"
#include "sdk/user.h"

#include "gtest/gtest.h"

#include <filesystem>

using namespace wwiv::core;
using namespace wwiv::sdk;

class UserManagerTest : public testing::Test {
public:
  UserManagerTest() : um(helper.config()) {
    for (auto i = 1; i <= 2; i++) {
      User u{};
      u.set_name(i == 1 ? "SYSOP" : "ALICE");
      u.sl(10);
      EXPECT_TRUE(um.writeuser(u, i));
    }
    Names names(helper.config());
    names.Add("SYSOP", 1);
    names.Add("ALICE", 2);
    names.Save();
  }

  void SetNode(int node, int user_number, bool online) {
    instancerec ir{};
    ir.number = static_cast<int16_t>(node);
    ir.user = static_cast<int16_t>(user_number);
    ir.flags = online ? INST_FLAGS_ONLINE : INST_FLAGS_NONE;
    Instances instances(helper.config());
    ASSERT_TRUE(instances.upsert(node, ir));
  }

  [[nodiscard]] bool Signalled(int node) const {
    return File::Exists(FilePath(helper.config().scratch_dir(node), READUSER_SEMAPHORE));
  }

  SdkHelper helper;
  UserManager um;
};

TEST_F(UserManagerTest, SaveSysopEdits_KeepsWhatChangedMeanwhile) {
  const auto before = um.readuser(2).value();
  auto after = before;
  after.sl(50);

  // Mail arrives while the sysop has the record open.
  auto disk = before;
  disk.email_waiting(3);
  ASSERT_TRUE(um.writeuser(disk, 2));

  ASSERT_TRUE(um.save_sysop_edits(2, before, after));

  const auto user = um.readuser(2).value();
  EXPECT_EQ(50, user.sl());
  EXPECT_EQ(3, user.email_waiting());
}

TEST_F(UserManagerTest, SaveSysopEdits_SignalsEveryNodeTheUserIsOn) {
  SetNode(1, 2, true);
  SetNode(2, 1, true);
  SetNode(3, 2, true);
  SetNode(4, 2, false);
  const auto before = um.readuser(2).value();
  ASSERT_TRUE(um.save_sysop_edits(2, before, before));
  EXPECT_FALSE(Signalled(1)) << "Nothing changed";

  auto after = before;
  after.sl(50);
  ASSERT_TRUE(um.save_sysop_edits(2, before, after));

  EXPECT_TRUE(Signalled(1));
  EXPECT_FALSE(Signalled(2));
  EXPECT_TRUE(Signalled(3));
  EXPECT_FALSE(Signalled(4));
}

TEST_F(UserManagerTest, DeleteAndRestore_Signal) {
  SetNode(1, 2, true);

  ASSERT_TRUE(um.delete_user(2));
  EXPECT_TRUE(um.readuser(2)->deleted());
  EXPECT_TRUE(Signalled(1));

  File::Remove(FilePath(helper.config().scratch_dir(1), READUSER_SEMAPHORE));
  um.restore_user(2);
  EXPECT_FALSE(um.readuser(2)->deleted());
  EXPECT_TRUE(Signalled(1));
}

TEST_F(UserManagerTest, ScratchDir_FallsBackToTemp) {
  auto& config = helper.config();
  config.scratch_format("");
  config.temp_format("t/%n");
  EXPECT_EQ(FilePath(config.root_directory(), File::FixPathSeparators("t/3")),
            config.scratch_dir(3));
  config.temp_format("");
  EXPECT_EQ(FilePath(config.root_directory(), File::FixPathSeparators("e/3/temp")),
            config.scratch_dir(3));
}
