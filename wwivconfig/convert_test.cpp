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
#include "core/test/wwivtest.h"
#include "gtest/gtest.h"
#include "sdk/user_password.h"
#include "sdk/vardec.h"
#include "wwivconfig/convert.h"
#include <cstring>

using namespace wwiv::sdk;
using namespace wwiv::wwivconfig::convert;

TEST(ConvertTest, ZeroReservedUserFields_ClearsThePasswordHashFields) {
  userrec u{};
  // Garbage everywhere res_gp used to be, as in a user.lst from before the hash existed.
  memset(&u.pw_hash_version, 0xa5, offsetof(userrec, qwk_max_msgs) - offsetof(userrec, pw_hash_version));
  memset(u.res_byte, 0xa5, sizeof(u.res_byte));
  memset(u.res_long, 0xa5, sizeof(u.res_long));
  memcpy(u.pw, "SECRET", 7);
  u.qwk_max_msgs = 1234;

  zero_reserved_user_fields(u);

  EXPECT_EQ(0, u.pw_hash_version);
  EXPECT_EQ(0u, u.pw_hash_iterations);
  for (const auto b : u.pw_salt) {
    EXPECT_EQ(0, b);
  }
  for (const auto b : u.pw_hash) {
    EXPECT_EQ(0, b);
  }
  for (const auto c : u.res_gp) {
    EXPECT_EQ(0, c);
  }
  for (const auto c : u.res_byte) {
    EXPECT_EQ(0, c);
  }
  for (const auto c : u.res_long) {
    EXPECT_EQ(0, c);
  }
  EXPECT_FALSE(has_user_password(u));
  // The legacy password and fields after res_gp are untouched.
  EXPECT_STREQ("SECRET", u.pw);
  EXPECT_EQ(1234, u.qwk_max_msgs);
}

TEST(ConvertTest, ZeroReservedUserFields_UserCanStillLogOnWithLegacyPassword) {
  userrec u{};
  memset(&u.pw_hash_version, 0xff, 53);
  memcpy(u.pw, "SECRET", 7);
  zero_reserved_user_fields(u);
  const password_policy_t policy{};
  const auto r = check_user_password(u, "secret", policy);
  EXPECT_TRUE(r.ok);
  EXPECT_EQ(password_source_t::legacy, r.source);
}


