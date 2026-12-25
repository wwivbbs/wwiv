/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2018-2022, WWIV Software Services         */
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
#include "core/clock.h"
#include "core/fake_clock.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "core/textfile.h"
#include "sdk/wwivd_config.h"
#include "wwivd/wwivd_non_http.h"

#include "gtest/gtest.h"
#include <atomic>
#include <chrono>
#include <map>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::strings;
using namespace wwiv::sdk;
using namespace wwiv::wwivd;

TEST(ColorTest, NoAnsi) {
  auto current = 7;
  EXPECT_EQ("", Color(14, false, current));
  EXPECT_EQ(7, current);
}

TEST(ColorTest, TracksTheCurrentColor) {
  auto current = 7;
  EXPECT_FALSE(Color(14, true, current).empty());
  EXPECT_EQ(14, current);
  // Same color: nothing to send.
  EXPECT_EQ("", Color(14, true, current));
  // From bold yellow to cyan, bold has to be turned off, which takes a reset.
  EXPECT_EQ("\x1b[0;36;40m", Color(3, true, current));
}

// Each caller has their own current color: one caller's menu doesn't
// change what's sent to another.
TEST(ColorTest, CallersDontShareState) {
  auto first = 7;
  auto second = 7;
  const auto expected = Color(14, true, first);
  EXPECT_EQ(expected, Color(14, true, second));
}

static wwivd_matrix_entry_t matrix_entry(char key, const std::string& name, bool require_ansi) {
  wwivd_matrix_entry_t e{};
  e.key = key;
  e.name = name;
  e.require_ansi = require_ansi;
  return e;
}

TEST(MatrixEntryForKeyTest, MatchesEitherCase) {
  const std::vector bbses{matrix_entry('A', "alpha", false), matrix_entry('b', "beta", false)};
  EXPECT_EQ("alpha", MatrixEntryForKey(bbses, 'a', false)->name);
  EXPECT_EQ("beta", MatrixEntryForKey(bbses, 'B', false)->name);
  EXPECT_FALSE(MatrixEntryForKey(bbses, 'C', true));
}

TEST(MatrixEntryForKeyTest, AnsiOnlyBbsNeedsAnsi) {
  const std::vector bbses{matrix_entry('A', "alpha", false), matrix_entry('G', "graphics", true)};
  EXPECT_FALSE(MatrixEntryForKey(bbses, 'G', false));
  EXPECT_EQ("graphics", MatrixEntryForKey(bbses, 'G', true)->name);
  EXPECT_EQ("alpha", MatrixEntryForKey(bbses, 'A', false)->name);
}

TEST(ScreenTextTest, CrLfAndSauce) {
  EXPECT_EQ("a\r\nb\r\nc", ScreenText("a\nb\r\nc"));
  EXPECT_EQ("\x1b[1mhi\r\n", ScreenText("\x1b[1mhi\n\x1aSAUCE00 trailer\n"));
  EXPECT_EQ("", ScreenText(""));
}

TEST(MailerCountdownTest, Dots) {
  const wwivd_blocking_t b{};
  EXPECT_EQ(".", MailerCountdown(b, true, 7));
  EXPECT_EQ(".", MailerCountdown(b, false, 7));
}

TEST(MailerCountdownTest, NumberAtPosition) {
  wwivd_blocking_t b{};
  b.mailer_countdown = wwivd_mailer_countdown_t::number;
  b.mailer_seconds = 10;
  b.mailer_countdown_x = 40;
  b.mailer_countdown_y = 12;
  // Saves the cursor (ESC 7), moves, draws, and restores it (ESC 8).
  const std::string save{'\x1b', '7'};
  const std::string restore{'\x1b', '8'};
  EXPECT_EQ(StrCat(save, "\x1b[12;40H 9", restore), MailerCountdown(b, true, 9));
  EXPECT_EQ(StrCat(save, "\x1b[12;40H10", restore), MailerCountdown(b, true, 10));
  // Without ANSI, or with no position, it's drawn in place.
  EXPECT_EQ(" 9\b\b", MailerCountdown(b, false, 9));
  b.mailer_countdown_x = 0;
  EXPECT_EQ(" 9\b\b", MailerCountdown(b, true, 9));
}

TEST(LoadMailerScreensTest, AnsiAndText) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("wwivd_mailer.ans", "ANSI\n");
  helper.CreateTempFile("wwivd_mailer.msg", "TEXT\n");
  helper.CreateTempFile("wwivd_mailer2.ans", "TWO");
  helper.CreateTempFile("wwivd_mailer_expired.msg", "BYE");
  wwivd_blocking_t b{};
  b.mailer_seconds = 5;

  const auto ansi = LoadMailerScreens(helper.TempDir(), b, true);
  EXPECT_EQ("ANSI\r\n", ansi.prompt);
  ASSERT_EQ(1u, ansi.frames.size());
  EXPECT_EQ("TWO", ansi.frames.at(2));
  // No _expired.ans, so the .msg.
  EXPECT_EQ("BYE", ansi.expired);

  const auto text = LoadMailerScreens(helper.TempDir(), b, false);
  EXPECT_EQ("TEXT\r\n", text.prompt);
  EXPECT_TRUE(text.frames.empty());
  EXPECT_EQ("BYE", text.expired);

  b.mailer_filename.clear();
  const auto none = LoadMailerScreens(helper.TempDir(), b, true);
  EXPECT_TRUE(none.prompt.empty());
  EXPECT_TRUE(none.frames.empty());
  EXPECT_TRUE(none.expired.empty());
}

TEST(LoadMailerScreensTest, NoFiles) {
  wwiv::core::test::FileHelper helper;
  const auto s = LoadMailerScreens(helper.TempDir(), wwivd_blocking_t{}, true);
  EXPECT_TRUE(s.prompt.empty());
  EXPECT_TRUE(s.frames.empty());
  EXPECT_TRUE(s.expired.empty());
}

TEST(LoadScreenTest, AnsOrMsg) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("matrix.ans", "ANSI\n");
  helper.CreateTempFile("matrix.msg", "TEXT\n");
  helper.CreateTempFile("textonly.msg", "ONLY TEXT");
  EXPECT_EQ("ANSI\r\n", LoadScreen(helper.TempDir(), "matrix", true));
  EXPECT_EQ("TEXT\r\n", LoadScreen(helper.TempDir(), "matrix", false));
  // No .ans, so ANSI callers get the .msg.
  EXPECT_EQ("ONLY TEXT", LoadScreen(helper.TempDir(), "textonly", true));
  EXPECT_EQ("", LoadScreen(helper.TempDir(), "missing", true));
  EXPECT_EQ("", LoadScreen(helper.TempDir(), "", true));
}

// wwivd can't translate WWIV color codes, so a .msg goes out without them.
TEST(LoadScreenTest, MsgWithoutColorCodes) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("colors.msg", "\x03"
                                      "1Hello |#2there |09friend\x1b[1;31m!\n");
  EXPECT_EQ("Hello there friend!\r\n", LoadScreen(helper.TempDir(), "colors", false));
  EXPECT_EQ("Hello there friend!\r\n", LoadScreen(helper.TempDir(), "colors", true));
}

TEST(CreateCommandLineTest, Substitutes) {
  const std::map<char, std::string> params{{'N', "3"}, {'H', "42"}};
  EXPECT_EQ("./bbs -XT -H42 -N3", CreateCommandLine("./bbs -XT -H@H -N@N", params));
  EXPECT_EQ("3", CreateCommandLine("@N", params));
  EXPECT_EQ("", CreateCommandLine("", params));
}

// An @ before anything else is dropped, so @@ is an @. One at the end stays.
TEST(CreateCommandLineTest, UnknownAndTrailing) {
  const std::map<char, std::string> params{{'N', "3"}};
  EXPECT_EQ("a@b", CreateCommandLine("a@@b", params));
  EXPECT_EQ("X", CreateCommandLine("@X", params));
  EXPECT_EQ("3@", CreateCommandLine("@N@", params));
}
