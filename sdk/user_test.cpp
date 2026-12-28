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
#include "core/fake_clock.h"
#include "sdk/config.h"
#include "sdk/user.h"

#include "gtest/gtest.h"
#include <cstring>
#include <string>

using namespace wwiv::sdk;

TEST(UserTest, Birthday) {
  User u;
  u.birthday_mdy(2, 15, 1980);

  EXPECT_EQ("02/15/80", u.birthday_mmddyy());
}

// These used to be strcpy'd into the record, so long text overwrote the
// fields after them.
TEST(UserTest, LongTextIsTruncated) {
  const std::string s(200, 'x');
  User u{};
  u.set_name(s);
  EXPECT_EQ(s.substr(0, 30), u.name());
  u.real_name(s);
  EXPECT_EQ(s.substr(0, 20), u.real_name());
  u.callsign(s);
  EXPECT_EQ(s.substr(0, 6), u.callsign());
  u.note(s);
  EXPECT_EQ(s.substr(0, 60), u.note());
  u.email_address(s);
  EXPECT_EQ(s.substr(0, 64), u.email_address());
  for (auto i = 0; i < 3; i++) {
    u.macro(i, s.c_str());
    EXPECT_EQ(s.substr(0, 80), u.macro(i));
  }
}

TEST(UserTest, YearsOld) {
  tm t{};
  t.tm_mon = 9;
  t.tm_mday = 25;
  t.tm_year = 120;
  const auto now = wwiv::core::DateTime::from_tm(&t);
  wwiv::core::FakeClock clock(now);
  User u{};
  u.birthday_mdy(10, 24, 1970);
  EXPECT_EQ(50, years_old(&u, clock));
}

TEST(UserAsvTest, SL) {
  User u{};
  u.sl(10);

  const validation_config_t v{"", 20, 0, 0, 0, 0};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(20, u.sl());
}

TEST(UserAsvTest, SL_Lower) {
  User u{};
  u.sl(50);

  const validation_config_t v{"", 20, 0, 0, 0, 0};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(50, u.sl());
}

TEST(UserAsvTest, DSL) {
  User u{};
  u.dsl(30);

  const validation_config_t v{"", 20, 50, 0, 0, 0};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(50, u.dsl());
}

TEST(UserAsvTest, DSL_Lower) {
  User u{};
  u.dsl(50);

  const validation_config_t v{"", 20, 30, 0, 0, 0};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(50, u.dsl());
}

User CreateUser(int sl, int dsl, int ar, int dar, uint16_t r) {
  User u{};
  u.sl(sl);
  u.dsl(dsl);
  u.ar_int(ar);
  u.dar_int(dar);
  u.restriction(r);
  return u;
}

TEST(UserAsvTest, AR) {
  User u = CreateUser(10, 0, 1, 0, 0);

  const validation_config_t v{"", 20, 0, 4, 0, 0};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(5, u.ar_int());
}

TEST(UserAsvTest, AR_Lower) {
  User u = CreateUser(10, 0, 1, 0, 0);

  const validation_config_t v{"", 10, 0, 3, 0, 0};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(3, u.ar_int());
}

TEST(UserAsvTest, DAR) {
  User u = CreateUser(10, 0, 0, 1, 0);

  const validation_config_t v{"", 20, 0, 0, 4, 0};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(5, u.dar_int());
}

TEST(UserAsvTest, DAR_Lower) {
  User u = CreateUser(10, 0, 0, 1, 0);

  const validation_config_t v{"", 10, 0, 0, 3, 0};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(3, u.dar_int());
}

TEST(UserAsvTest, Restrict) {
  auto u = CreateUser(10, 0, 1, 0, 2);

  const validation_config_t v{"", 20, 0, 1, 0, 4};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(0, u.restriction());
}

TEST(UserAsvTest, Restrict_Lower) {
  auto u = CreateUser(10, 0, 1, 0, 6);

  const validation_config_t v{"", 10, 0, 3, 0, 4};
  ASSERT_TRUE(u.asv(v));
  EXPECT_EQ(4, u.restriction());
}

namespace {
const std::vector<uint8_t> kNewuserColors{7, 11, 14, 13, 31, 10, 12, 9, 5, 3};
const std::vector<uint8_t> kNewuserBwColors{7, 15, 15, 15, 112, 15, 15, 7, 7, 7};
} // namespace

TEST(UserTest, FixZeroedColors_AllZero) {
  User u;
  ASSERT_TRUE(u.fix_zeroed_colors(kNewuserColors, kNewuserBwColors));
  for (int i = 0; i <= 9; i++) {
    EXPECT_EQ(kNewuserColors[i], u.raw_color(i));
    EXPECT_EQ(kNewuserBwColors[i], u.bwcolor(i));
  }
}

TEST(UserTest, FixZeroedColors_Colors8And9Zero) {
  User u;
  for (int i = 0; i <= 7; i++) {
    u.color(i, kNewuserColors[i]);
    u.bwcolor(i, kNewuserBwColors[i]);
  }
  ASSERT_TRUE(u.fix_zeroed_colors(kNewuserColors, kNewuserBwColors));
  for (int i = 0; i <= 9; i++) {
    EXPECT_EQ(kNewuserColors[i], u.raw_color(i));
    EXPECT_EQ(kNewuserBwColors[i], u.bwcolor(i));
  }
}

TEST(UserTest, FixZeroedColors_UnchangedWhenSet) {
  User u;
  for (int i = 0; i <= 9; i++) {
    u.color(i, kNewuserColors[i]);
    u.bwcolor(i, kNewuserBwColors[i]);
  }
  EXPECT_FALSE(u.fix_zeroed_colors(kNewuserColors, kNewuserBwColors));
  for (int i = 0; i <= 9; i++) {
    EXPECT_EQ(kNewuserColors[i], u.raw_color(i));
    EXPECT_EQ(kNewuserBwColors[i], u.bwcolor(i));
  }
}

TEST(UserTest, FixZeroedColors_IndependentColorAndBw) {
  User u;
  for (int i = 0; i <= 9; i++) {
    u.bwcolor(i, kNewuserBwColors[i]);
  }
  ASSERT_TRUE(u.fix_zeroed_colors(kNewuserColors, kNewuserBwColors));
  for (int i = 0; i <= 9; i++) {
    EXPECT_EQ(kNewuserColors[i], u.raw_color(i));
    EXPECT_EQ(kNewuserBwColors[i], u.bwcolor(i));
  }
}

TEST(UserTest, FixZeroedColors_OneSlotSetLeavesOthers) {
  User u;
  u.color(3, 13);
  ASSERT_TRUE(u.fix_zeroed_colors(kNewuserColors, kNewuserBwColors));
  EXPECT_EQ(13, u.raw_color(3));
  for (int i = 0; i <= 9; i++) {
    if (i != 3) {
      EXPECT_EQ(kNewuserColors[i], u.raw_color(i));
    }
    EXPECT_EQ(kNewuserBwColors[i], u.bwcolor(i));
  }
}

TEST(UserTest, FixZeroedColors_SingleZeroSlot) {
  User u;
  for (int i = 0; i <= 9; i++) {
    u.color(i, kNewuserColors[i]);
    u.bwcolor(i, kNewuserBwColors[i]);
  }
  u.color(2, 0);
  ASSERT_TRUE(u.fix_zeroed_colors(kNewuserColors, kNewuserBwColors));
  for (int i = 0; i <= 9; i++) {
    EXPECT_EQ(kNewuserColors[i], u.raw_color(i));
    EXPECT_EQ(kNewuserBwColors[i], u.bwcolor(i));
  }
}

TEST(UserTest, FixZeroedColors_Color0Zero) {
  User u;
  for (int i = 0; i <= 9; i++) {
    u.color(i, kNewuserColors[i]);
    u.bwcolor(i, kNewuserBwColors[i]);
  }
  u.color(0, 0);
  ASSERT_TRUE(u.fix_zeroed_colors(kNewuserColors, kNewuserBwColors));
  EXPECT_EQ(kNewuserColors[0], u.raw_color(0));
  for (int i = 1; i <= 9; i++) {
    EXPECT_EQ(kNewuserColors[i], u.raw_color(i));
  }
}

TEST(UserTest, CopySysopEdits_AllFields) {
  User session{};
  session.sl(10);
  session.dsl(10);
  session.set_name("OLDHANDLE");
  session.password("OLDPASS");
  session.logons(5);
  session.messages_posted(7);
  session.increment_uploaded();

  User disk{};
  disk.sl(50);
  disk.dsl(40);
  disk.ar_int(0x0003);
  disk.dar_int(0x0005);
  disk.restriction(0x0009);
  disk.exempt(0x0001);
  disk.set_inact(User::userInactive);
  disk.set_name("NEWHANDLE");
  disk.password("NEWPASS");
  disk.data.pw_hash_version = 1;
  disk.data.pw_hash_iterations = 210000;
  memset(disk.data.pw_salt, 0x11, sizeof(disk.data.pw_salt));
  memset(disk.data.pw_hash, 0x22, sizeof(disk.data.pw_hash));
  disk.real_name("New Real Name");
  disk.city("Springfield");
  disk.note("Sysop note");
  disk.email_address("new@example.com");
  disk.logons(1);
  disk.messages_posted(1);

  const auto before = session;
  EXPECT_TRUE(session.copy_sysop_edits(before, disk));

  // Sysop-editable fields come from disk.
  EXPECT_EQ(50, session.sl());
  EXPECT_EQ(40, session.dsl());
  EXPECT_EQ(0x0003, session.ar_int());
  EXPECT_EQ(0x0005, session.dar_int());
  EXPECT_EQ(0x0009, session.restriction());
  EXPECT_EQ(0x0001, session.exempt());
  EXPECT_TRUE(session.inactive());
  EXPECT_EQ("NEWHANDLE", session.name());
  EXPECT_EQ("NEWPASS", session.password());
  // The password hash comes from disk with the password.
  EXPECT_EQ(1, session.data.pw_hash_version);
  EXPECT_EQ(210000u, session.data.pw_hash_iterations);
  EXPECT_EQ(0x11, session.data.pw_salt[15]);
  EXPECT_EQ(0x22, session.data.pw_hash[31]);
  EXPECT_EQ("New Real Name", session.real_name_or_empty());
  EXPECT_EQ("Springfield", session.city());
  EXPECT_EQ("Sysop note", session.note());
  EXPECT_EQ("new@example.com", session.email_address());

  // Session-owned counters stay as they were in memory.
  EXPECT_EQ(5, session.logons());
  EXPECT_EQ(7, session.messages_posted());
  EXPECT_EQ(1, session.uploaded());
}

TEST(UserTest, CopySysopEdits) {
  User before{};
  before.sl(10);
  before.ar_int(0x0001);
  before.set_name("HANDLE");
  before.password("OLDPASS");
  before.city("Springfield");
  before.email_waiting(1);

  // The sysop changed the SL and cleared the city.
  auto after = before;
  after.sl(50);
  after.city("");
  // Same text, with something else after the NUL.
  after.data.name[10] = 'X';

  // Meanwhile the user changed the password and AR, and got mail.
  auto user = before;
  user.password("NEWPASS");
  user.ar_int(0x0003);
  user.set_name("NEWHANDLE");
  user.email_waiting(2);

  EXPECT_TRUE(user.copy_sysop_edits(before, after));
  EXPECT_FALSE(user.copy_sysop_edits(after, after));

  EXPECT_EQ(50, user.sl());
  EXPECT_EQ("", user.city());
  EXPECT_EQ("NEWPASS", user.password());
  EXPECT_EQ(0x0003, user.ar_int());
  EXPECT_EQ("NEWHANDLE", user.name());
  EXPECT_EQ(2, user.email_waiting());
}

TEST(UserTest, SessionScreenSize_NotSaved) {
  User u{};
  u.screen_width(80);
  u.screen_lines(25);

  u.set_session_screen_size(100, 40);
  EXPECT_EQ(100, u.screen_width());
  EXPECT_EQ(40, u.screen_lines());
  // The saved record is unchanged, and that's what gets written.
  EXPECT_EQ(80, u.saved_screen_width());
  EXPECT_EQ(25, u.saved_screen_lines());
  EXPECT_EQ(80, u.data.screenchars);
  EXPECT_EQ(25, u.data.screenlines);

  // Copies keep the session size.
  const User copy(u);
  EXPECT_EQ(100, copy.screen_width());
  EXPECT_EQ(40, copy.screen_lines());

  // Setting a size (defaults menu, new user) saves it and drops the session size.
  u.screen_lines(50);
  EXPECT_EQ(80, u.screen_width());
  EXPECT_EQ(50, u.screen_lines());
  EXPECT_EQ(50, u.data.screenlines);

  u.set_session_screen_size(100, 40);
  u.clear_session_screen_size();
  EXPECT_EQ(80, u.screen_width());
  EXPECT_EQ(50, u.screen_lines());
}

TEST(UserTest, SessionScreenSize_RejectsUnusableSizes) {
  User u{};
  u.screen_width(80);
  u.screen_lines(25);

  u.set_session_screen_size(100, 40);
  for (const auto& [w, h] :
       {std::pair{0, 0}, std::pair{-1, 40}, std::pair{100, 0}, std::pair{19, 40}, std::pair{100, 9},
        std::pair{256, 40}, std::pair{100, 256}}) {
    u.set_session_screen_size(w, h);
    EXPECT_EQ(100, u.screen_width()) << w << "x" << h;
    EXPECT_EQ(40, u.screen_lines()) << w << "x" << h;
  }

  // The smallest sizes detection accepts are fine.
  u.set_session_screen_size(20, 10);
  EXPECT_EQ(20, u.screen_width());
  EXPECT_EQ(10, u.screen_lines());
}
