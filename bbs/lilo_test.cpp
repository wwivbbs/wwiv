/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*                Copyright (C)2026, WWIV Software Services               */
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
#include "bbs/lilo.h"

#include "gtest/gtest.h"
#include "bbs/bbs.h"
#include "bbs/bbs_helper.h"
#include "bbs/shortmsg.h"
#include "core/datafile.h"
#include "core/file.h"
#include "sdk/filenames.h"
#include "sdk/ssm.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"

using namespace wwiv::core;
using namespace wwiv::sdk;

class LiloLogoffTest : public testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    a()->init_status_and_instances_for_test();
    helper.config().max_users(100);
    helper.config().raw_config().userreclen = sizeof(userrec);
    helper.config().qscn_len(64);
    a()->init_users_for_test();
    UserManager um(helper.config());
    User u{};
    User::CreateNewUserRecord(&u, 50, 20, 0, 0.1234f, {7, 11, 14, 13, 31, 10, 12, 9, 5, 3},
                              {7, 15, 15, 15, 112, 15, 15, 7, 7, 7});
    u.set_name("FRANK");
    ASSERT_TRUE(um.writeuser(&u, 1));
    ASSERT_TRUE(a()->ReadCurrentUser(1));
    received_short_message(false);
  }

  // The short message waiting flag of user #1 as stored on disk.
  bool DiskSmw() {
    UserManager um(helper.config());
    return um.readuser(1)->ssm();
  }

  BbsHelper helper;
};

// A short message left for the user while online, with no short messages read
// at logon, keeps the short message waiting flag after logoff.
TEST_F(LiloLogoffTest, Logoff_KeepsShortMessageWaitingSetWhileOnline) {
  SSM ssm(helper.config(), *a()->users());
  ASSERT_TRUE(ssm.send_local(1, "JOE sent you email."));
  ASSERT_TRUE(DiskSmw());
  ASSERT_FALSE(helper.user()->ssm());

  logoff();

  EXPECT_TRUE(DiskSmw());
}

// With no short messages waiting, logoff leaves the flag clear.
TEST_F(LiloLogoffTest, Logoff_NoShortMessages_FlagClear) {
  logoff();

  EXPECT_FALSE(DiskSmw());
}
