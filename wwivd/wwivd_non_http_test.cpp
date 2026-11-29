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
#include "sdk/config.h"
#include "sdk/wwivd_config.h"
#include "wwivd/wwivd_non_http.h"

#include "gtest/gtest.h"
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::strings;
using namespace wwiv::sdk;
using namespace wwiv::wwivd;

TEST(GoodIps, IsAlwaysAllowed) {
  const std::vector<std::string> lines{"10.0.0.1", "192.168.0.1 # This is line #2"};
  GoodIp ip(lines);
  EXPECT_TRUE(ip.IsAlwaysAllowed("10.0.0.1"));
  EXPECT_TRUE(ip.IsAlwaysAllowed("192.168.0.1"));

  EXPECT_FALSE(ip.IsAlwaysAllowed("10.0.0.2"));
}

TEST(BadIps, Smoke) {
  wwiv::core::test::FileHelper helper;
  auto fn = helper.CreateTempFile("badip.txt", "10.0.0.1\r\n8.8.8.8\r\n");
  FakeClock clock(DateTime::now());
  BadIp ip(fn, clock);
  EXPECT_TRUE(ip.IsBlocked("10.0.0.1"));
  EXPECT_TRUE(ip.IsBlocked("8.8.8.8"));
  EXPECT_FALSE(ip.IsBlocked("4.4.4.4"));
  ip.Block("1.1.1.1");
  EXPECT_TRUE(ip.IsBlocked("1.1.1.1"));

  TextFile tf(fn, "rt");
  auto contents = tf.ReadFileIntoString();
  EXPECT_TRUE(contents.find("1.1.1.1") != contents.npos);
  EXPECT_TRUE(ip.IsBlocked("10.0.0.1"));
  EXPECT_TRUE(ip.IsBlocked("8.8.8.8"));
  EXPECT_FALSE(ip.IsBlocked("4.4.4.4"));
}

// Connection threads check badip.txt while AutoBlocker adds to it.
TEST(BadIps, ConcurrentBlockAndCheck) {
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "10.0.0.1\r\n");
  FakeClock clock(DateTime::now());
  BadIp ip(fn, clock);
  constexpr int kWriters = 4;
  constexpr int kPerWriter = 50;
  std::atomic<bool> done{false};
  {
    std::vector<std::jthread> threads;
    for (auto r = 0; r < 4; r++) {
      threads.emplace_back([&] {
        while (!done) {
          EXPECT_TRUE(ip.IsBlocked("10.0.0.1"));
          (void)ip.IsBlocked("192.168.1.1");
        }
      });
    }
    std::vector<std::jthread> writers;
    for (auto w = 0; w < kWriters; w++) {
      writers.emplace_back([&, w] {
        for (auto i = 0; i < kPerWriter; i++) {
          ip.Block(StrCat("192.168.", w, ".", i));
        }
      });
    }
    writers.clear();
    done = true;
  }
  for (auto w = 0; w < kWriters; w++) {
    for (auto i = 0; i < kPerWriter; i++) {
      EXPECT_TRUE(ip.IsBlocked(StrCat("192.168.", w, ".", i)));
    }
  }
  // Each append is a whole line.
  TextFile tf(fn, "rt");
  const auto lines = tf.ReadFileIntoVector();
  ASSERT_EQ(1u + kWriters * kPerWriter, lines.size());
  for (const auto& line : lines) {
    EXPECT_TRUE(line == "10.0.0.1" || line.find(" # AutoBlocked by wwivd on: ") != line.npos)
        << line;
  }
}

TEST(AutoBlock, ShouldBlock) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.auto_bl_seconds = 2;
  b.auto_bl_sessions = 1;
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "10.0.0.1\r\n8.8.8.8\r\n");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  EXPECT_FALSE(blocker.blocked("1.1.1.1"));
  blocker.Connection("1.1.1.1");
  clock.tick(1s);
  blocker.Connection("1.1.1.1");
  EXPECT_TRUE(blocker.blocked("1.1.1.1"));
  EXPECT_FALSE(bip->IsBlocked("1.1.1.1"));
}

TEST(AutoBlock, Escalate1) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.auto_bl_seconds = 2;
  b.auto_bl_sessions = 1;
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "10.0.0.1\r\n8.8.8.8\r\n");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  EXPECT_FALSE(blocker.blocked("1.1.1.1"));
  blocker.Connection("1.1.1.1");
  clock.tick(1s);
  blocker.Connection("1.1.1.1");
  EXPECT_TRUE(blocker.blocked("1.1.1.1"));
  EXPECT_EQ(1, blocker.auto_blocked().at("1.1.1.1").count);
  // not blocked permanently yet.
  EXPECT_FALSE(bip->IsBlocked("1.1.1.1"));
}

TEST(AutoBlock, Escalate_All) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.auto_bl_seconds = 2;
  b.auto_bl_sessions = 1;
  b.block_duration.emplace_back("1m");
  b.block_duration.emplace_back("2m");
  b.block_duration.emplace_back("3m");
  b.block_duration.emplace_back("4m");
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "10.0.0.1\r\n8.8.8.8\r\n");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  EXPECT_FALSE(blocker.blocked("1.1.1.1"));
  blocker.Connection("1.1.1.1");
  clock.tick(1s);
  blocker.Connection("1.1.1.1");
  EXPECT_TRUE(blocker.blocked("1.1.1.1"));
  EXPECT_EQ(1, blocker.auto_blocked().at("1.1.1.1").count);
  // not blocked permanently yet.
  EXPECT_FALSE(bip->IsBlocked("1.1.1.1"));

  clock.tick(61s);
  blocker.Connection("1.1.1.1");
  blocker.Connection("1.1.1.1");
  EXPECT_TRUE(blocker.blocked("1.1.1.1"));
  EXPECT_EQ(2, blocker.auto_blocked().at("1.1.1.1").count);
  // not blocked permanently yet.
  EXPECT_FALSE(bip->IsBlocked("1.1.1.1"));

  clock.tick(121s);
  blocker.Connection("1.1.1.1");
  blocker.Connection("1.1.1.1");
  EXPECT_TRUE(blocker.blocked("1.1.1.1"));
  EXPECT_EQ(3, blocker.auto_blocked().at("1.1.1.1").count);
  // not blocked permanently yet.
  EXPECT_FALSE(bip->IsBlocked("1.1.1.1"));

  clock.tick(181s);
  blocker.Connection("1.1.1.1");
  blocker.Connection("1.1.1.1");
  EXPECT_TRUE(blocker.blocked("1.1.1.1"));
  EXPECT_EQ(4, blocker.auto_blocked().at("1.1.1.1").count);
  // not blocked permanently yet.
  EXPECT_FALSE(bip->IsBlocked("1.1.1.1"));


  clock.tick(241s);
  blocker.Connection("1.1.1.1");
  blocker.Connection("1.1.1.1");
  EXPECT_FALSE(blocker.blocked("1.1.1.1"));
  // blocked permanently yet.
  EXPECT_TRUE(bip->IsBlocked("1.1.1.1"));

  // Once it's blocked for good, more connections are refused without
  // starting a new auto-block.
  EXPECT_FALSE(blocker.Connection("1.1.1.1"));
  EXPECT_FALSE(blocker.blocked("1.1.1.1"));
  EXPECT_FALSE(blocker.auto_blocked().contains("1.1.1.1"));
}

TEST(AutoBlock, ShouldNotBlock) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.auto_bl_seconds = 1;
  b.auto_bl_sessions = 1;
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "10.0.0.1\r\n8.8.8.8\r\n");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  EXPECT_FALSE(bip->IsBlocked("1.1.1.1"));
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));
  clock.tick(2s);
  // The first connection has aged out, so this one is on its own.
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));
  EXPECT_FALSE(blocker.blocked("1.1.1.1"));
  EXPECT_FALSE(bip->IsBlocked("1.1.1.1"));
}

// Addresses with no recent connections are forgotten.
TEST(AutoBlock, ForgetsQuietAddresses) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.auto_bl_seconds = 10;
  b.auto_bl_sessions = 3;
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));
  EXPECT_TRUE(blocker.Connection("2.2.2.2"));
  EXPECT_EQ(2u, blocker.recent_sessions().size());

  clock.tick(11s);
  EXPECT_TRUE(blocker.Connection("3.3.3.3"));
  const auto recent = blocker.recent_sessions();
  ASSERT_EQ(1u, recent.size());
  EXPECT_TRUE(recent.contains("3.3.3.3"));
}

// Connections in the same second each count toward auto_bl_sessions.
TEST(AutoBlock, BurstInOneSecond) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.auto_bl_seconds = 10;
  b.auto_bl_sessions = 3;
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));
  EXPECT_FALSE(blocker.Connection("1.1.1.1"));
  EXPECT_TRUE(blocker.blocked("1.1.1.1"));
  EXPECT_FALSE(blocker.blocked("2.2.2.2"));
}

// With badip.txt turned off, an address listed there isn't refused.
TEST(AutoBlock, IgnoresBadIpTxtWhenItsOff) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.use_badip_txt = false;
  b.auto_bl_seconds = 10;
  b.auto_bl_sessions = 3;
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "1.1.1.1\r\n");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  ASSERT_TRUE(bip->IsBlocked("1.1.1.1"));
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));

  b.use_badip_txt = true;
  AutoBlocker blocker_on(bip, b, helper.TempDir(), clock);
  EXPECT_FALSE(blocker_on.Connection("1.1.1.1"));
}

// With badip.txt off, using up every block step leaves the address blocked
// for good in the auto-block list, even across a restart.
TEST(AutoBlock, PermanentWhenBadIpTxtOff) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.use_badip_txt = false;
  b.auto_bl_seconds = 2;
  b.auto_bl_sessions = 2;
  b.block_duration = {"1m", "1m", "1m", "1m"};
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  for (int i = 0; i < 5; i++) {
    EXPECT_TRUE(blocker.Connection("1.1.1.1")) << i;
    EXPECT_FALSE(blocker.Connection("1.1.1.1")) << i;
    clock.tick(61s);
  }
  EXPECT_EQ(0, blocker.auto_blocked().at("1.1.1.1").expiration);
  clock.tick(std::chrono::hours(24 * 400));
  EXPECT_TRUE(blocker.blocked("1.1.1.1"));
  EXPECT_FALSE(blocker.Connection("1.1.1.1"));

  AutoBlocker reloaded(bip, b, helper.TempDir(), clock);
  EXPECT_TRUE(reloaded.blocked("1.1.1.1"));
}

// The connections that led to a block don't count again once it ends.
TEST(AutoBlock, BlockClearsConnections) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.auto_bl_seconds = 600;
  b.auto_bl_sessions = 3;
  b.block_duration = {"1m", "1h", "1d", "30d"};
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));
  EXPECT_FALSE(blocker.Connection("1.1.1.1"));
  clock.tick(61s);
  EXPECT_TRUE(blocker.Connection("1.1.1.1"));
  EXPECT_EQ(1, blocker.auto_blocked().at("1.1.1.1").count);
}

// Connection threads update the AutoBlocker while /blocking reads it.
TEST(AutoBlock, ConcurrentConnectionsAndReads) {
  wwivd_blocking_t b{};
  b.auto_blocklist = true;
  b.auto_bl_seconds = 60;
  b.auto_bl_sessions = 3;
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("badip.txt", "");
  FakeClock clock(DateTime::now());
  auto bip = std::make_shared<BadIp>(fn, clock);
  AutoBlocker blocker(bip, b, helper.TempDir(), clock);
  std::atomic<bool> done{false};
  {
    std::jthread reader([&] {
      while (!done) {
        for (const auto& [ip, e] : blocker.auto_blocked()) {
          EXPECT_GT(e.count, 0) << ip;
        }
        (void)blocker.recent_sessions();
        (void)blocker.blocked("10.0.0.1");
      }
    });
    std::vector<std::jthread> callers;
    for (auto t = 0; t < 4; t++) {
      callers.emplace_back([&, t] {
        for (auto i = 0; i < 20; i++) {
          // The fake clock doesn't move, and connections in the same second
          // count once, so block each address directly too.
          const auto ip = StrCat("10.", t, ".0.", i);
          blocker.Connection(ip);
          blocker.escalate_block(ip);
          blocker.Connection(ip);
        }
      });
    }
    callers.clear();
    done = true;
  }
  EXPECT_EQ(80u, blocker.auto_blocked().size());
}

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

// matrix_filename (and the fake mailer settings) are saved and read back.
TEST(WwivdConfigTest, SaveAndLoad) {
  wwiv::core::test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  wwivd_config_t c{};
  c.matrix_filename = "matrix";
  c.blocking.mailer_filename = "mymailer";
  c.blocking.mailer_seconds = 7;
  ASSERT_TRUE(c.Save(config));

  wwivd_config_t loaded{};
  ASSERT_TRUE(loaded.Load(config));
  EXPECT_EQ("matrix", loaded.matrix_filename);
  EXPECT_EQ("mymailer", loaded.blocking.mailer_filename);
  EXPECT_EQ(7, loaded.blocking.mailer_seconds);
}
