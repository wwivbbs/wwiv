/**************************************************************************/
#include <chrono>
/*                                                                        */
/*                              WWIV Version 5.x                          */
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
/*                                                                        */
/**************************************************************************/
#include "gtest/gtest.h"

#include "bbs/bbs_helper.h"
#include "common/input.h"
#include "common/message_editor_data.h"
#include "common/mouse.h"
#include "common/output.h"
#include "fsed/fsed.h"
#include "fsed/model.h"
#include "local_io/keycodes.h"
#include <stdexcept>
#include <string>

using wwiv::sdk::User;
using namespace wwiv::common;
using namespace wwiv::local::io;

// Drives mouse reports through the real remote input path (bgetch_event)
// and the FSED, the way a caller's terminal sends them.
class MouseInputTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    helper.user()->set_flag(User::flag_ansi, true);
    helper.user()->screen_width(80);
    helper.user()->screen_lines(24);
    helper.sess().ok_modem_stuff(true);
    helper.sess().outcom(true);
    helper.sess().incom(true);
    bin.set_mouse_reporting(false);
    helper.io()->rcaptured();
  }

  void TearDown() override { bin.set_mouse_reporting(false); }

  static int count(const std::string& haystack, std::string_view needle) {
    int n = 0;
    for (auto pos = haystack.find(needle); pos != std::string::npos;
         pos = haystack.find(needle, pos + 1)) {
      ++n;
    }
    return n;
  }

  BbsHelper helper{};
};

TEST_F(MouseInputTest, Guard_TurnsReportingOnAndOff) {
  {
    ScopedMouseReporting mouse(bout, bin);
    EXPECT_TRUE(mouse.active());
    EXPECT_TRUE(bin.mouse_reporting());
    EXPECT_EQ(std::string(kMouseReportingOn), helper.io()->rcaptured());
    // Nested guards do not send the codes again.
    {
      ScopedMouseReporting inner(bout, bin);
      EXPECT_FALSE(inner.active());
    }
    EXPECT_TRUE(bin.mouse_reporting());
    EXPECT_EQ("", helper.io()->rcaptured());
  }
  EXPECT_FALSE(bin.mouse_reporting());
  EXPECT_EQ(std::string(kMouseReportingOff), helper.io()->rcaptured());
}

TEST_F(MouseInputTest, Guard_OffOnException) {
  try {
    ScopedMouseReporting mouse(bout, bin);
    throw std::runtime_error("boom");
  } catch (const std::runtime_error&) {
  }
  EXPECT_FALSE(bin.mouse_reporting());
  const auto sent = helper.io()->rcaptured();
  EXPECT_EQ(std::string(kMouseReportingOn) + std::string(kMouseReportingOff), sent);
}

TEST_F(MouseInputTest, Guard_NothingForNonAnsiCaller) {
  helper.user()->set_flag(User::flag_ansi, false);
  {
    ScopedMouseReporting mouse(bout, bin);
    EXPECT_FALSE(mouse.active());
    EXPECT_FALSE(bin.mouse_reporting());
  }
  EXPECT_EQ("", helper.io()->rcaptured());
}

TEST_F(MouseInputTest, Guard_NothingForLocalSession) {
  helper.sess().incom(false);
  {
    ScopedMouseReporting mouse(bout, bin);
    EXPECT_FALSE(mouse.active());
  }
  EXPECT_EQ("", helper.io()->rcaptured());
}

TEST_F(MouseInputTest, Pause_TurnsOffAndBackOn) {
  ScopedMouseReporting mouse(bout, bin);
  helper.io()->rcaptured();
  {
    ScopedMousePause pause(bout, bin);
    EXPECT_FALSE(bin.mouse_reporting());
    EXPECT_EQ(std::string(kMouseReportingOff), helper.io()->rcaptured());
  }
  EXPECT_TRUE(bin.mouse_reporting());
  EXPECT_EQ(std::string(kMouseReportingOn), helper.io()->rcaptured());
}

TEST_F(MouseInputTest, Pause_NoOpWhenReportingOff) {
  {
    ScopedMousePause pause(bout, bin);
  }
  EXPECT_FALSE(bin.mouse_reporting());
  EXPECT_EQ("", helper.io()->rcaptured());
}

TEST_F(MouseInputTest, Bgetch_SgrClickWhileOn) {
  ScopedMouseReporting mouse(bout, bin);
  helper.io()->push_remote_keys("\x1b[<0;12;7Ma");
  EXPECT_EQ(COMMAND_MOUSE, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  const auto& e = bin.last_mouse_event();
  EXPECT_EQ(12, e.x);
  EXPECT_EQ(7, e.y);
  EXPECT_TRUE(is_left_button_press(e));
  EXPECT_EQ('a', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

TEST_F(MouseInputTest, Bgetch_SgrIgnoredWhenOff) {
  // A late or stray report is swallowed whole; nothing leaks as text.
  helper.io()->push_remote_keys("\x1b[<0;12;7Mb");
  EXPECT_EQ(0, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ('b', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

TEST_F(MouseInputTest, Bgetch_ArrowKeysStillWork) {
  ScopedMouseReporting mouse(bout, bin);
  helper.io()->push_remote_keys("\x1b[A\x1b[3~");
  EXPECT_EQ(COMMAND_UP, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(COMMAND_DELETE, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

TEST_F(MouseInputTest, Bgetch_LegacyClickWhileOn) {
  ScopedMouseReporting mouse(bout, bin);
  // ESC [ M, button 0 + 32, x 10 + 32, y 5 + 32.
  helper.io()->push_remote_keys(std::string("\x1b[M") + static_cast<char>(32) +
                                static_cast<char>(42) + static_cast<char>(37) + "c");
  EXPECT_EQ(COMMAND_MOUSE, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(10, bin.last_mouse_event().x);
  EXPECT_EQ(5, bin.last_mouse_event().y);
  EXPECT_EQ('c', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

// The whole editor: type two lines, click into the first one, type, then
// save with /S.  Edit rows start at screen row 6 (4 header rows, top bar).
TEST_F(MouseInputTest, Fsed_ClickMovesCursor) {
  std::string keys = "Hello\rWorld\r";
  keys += "\x1b[<0;3;6M\x1b[<0;3;6m"; // click row 6 col 3: line 0, before the first 'l'
  keys += "X";
  keys += "\x1b[<2;5;7M";  // right click: ignored
  keys += "\x1b[<0;10;2M"; // header click: ignored
  keys += "Y";
  keys += "\x1b[<0;1;20M"; // below the text: last (empty) line
  keys += "/S";
  helper.io()->push_remote_keys(keys);

  MessageEditorData data("tester");
  wwiv::fsed::FsedModel ed(255);
  ASSERT_TRUE(wwiv::fsed::fsed(helper.context(), ed, data, true));
  const auto lines = ed.to_lines(false);
  ASSERT_GE(lines.size(), 2u);
  EXPECT_EQ("HeXYllo", lines[0]);
  EXPECT_EQ("World", lines[1]);

  EXPECT_FALSE(bin.mouse_reporting());
  const auto sent = helper.io()->rcaptured();
  const auto on = sent.find(kMouseReportingOn);
  const auto off = sent.rfind(kMouseReportingOff);
  ASSERT_NE(std::string::npos, on);
  ASSERT_NE(std::string::npos, off);
  EXPECT_LT(on, off);
  // Every "on" is matched by an "off" (the menu pauses reporting too).
  EXPECT_EQ(count(sent, kMouseReportingOn), count(sent, kMouseReportingOff));
  // The mouse reports never reached the screen as text.
  EXPECT_EQ(std::string::npos, sent.find("[<"));
}

TEST_F(MouseInputTest, Fsed_NonAnsiCaller_NoMouseCodes) {
  helper.user()->set_flag(User::flag_ansi, false);
  helper.io()->push_remote_keys("Hi\r/S");
  MessageEditorData data("tester");
  wwiv::fsed::FsedModel ed(255);
  ASSERT_TRUE(wwiv::fsed::fsed(helper.context(), ed, data, true));
  const auto sent = helper.io()->rcaptured();
  EXPECT_EQ(std::string::npos, sent.find("\x1b[?1000"));
}

// Finding 2: legacy coordinates past column/row 95 arrive as bytes >= 0x80.
TEST_F(MouseInputTest, Bgetch_LegacyWideCoordinates) {
  ScopedMouseReporting mouse(bout, bin);
  const auto legacy = [](int b, int x, int y) {
    std::string s("\x1b[M");
    s.push_back(static_cast<char>(b + 32));
    s.push_back(static_cast<char>(x + 32));
    s.push_back(static_cast<char>(y + 32));
    return s;
  };
  helper.io()->push_remote_keys(legacy(0, 120, 40) + legacy(0, 10, 100) + legacy(0, 200, 150) +
                                "d");
  EXPECT_EQ(COMMAND_MOUSE, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(120, bin.last_mouse_event().x);
  EXPECT_EQ(40, bin.last_mouse_event().y);
  EXPECT_EQ(COMMAND_MOUSE, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(10, bin.last_mouse_event().x);
  EXPECT_EQ(100, bin.last_mouse_event().y);
  EXPECT_EQ(COMMAND_MOUSE, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(200, bin.last_mouse_event().x);
  EXPECT_EQ(150, bin.last_mouse_event().y);
  EXPECT_EQ('d', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

// Finding 1: a late legacy report after reporting was turned off is
// consumed, not typed.
TEST_F(MouseInputTest, Bgetch_LateLegacyReportAfterOffIsConsumed) {
  {
    ScopedMouseReporting mouse(bout, bin);
  }
  ASSERT_FALSE(bin.mouse_reporting());
  ASSERT_TRUE(bin.mouse_reporting_used());
  std::string late("\x1b[M");
  late.push_back(static_cast<char>(32));
  late.push_back('Y'); // column 57
  late.push_back('1'); // row 17
  helper.io()->push_remote_keys(late + "Z");
  EXPECT_EQ(0, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ('Z', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

// A late legacy report during a pause (ESC menu) is consumed too.
TEST_F(MouseInputTest, Bgetch_LateLegacyReportDuringPauseIsConsumed) {
  ScopedMouseReporting mouse(bout, bin);
  {
    ScopedMousePause pause(bout, bin);
    helper.io()->push_remote_keys(std::string("\x1b[M") + " YY" + "N");
    EXPECT_EQ(0, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
    EXPECT_EQ('N', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  }
}

// If mouse reporting was never turned on this session, ESC [ M keeps its
// old meaning and the following bytes are left alone (SCO-style F1).
TEST_F(MouseInputTest, Bgetch_EscBracketM_UntouchedWhenMouseNeverUsed) {
  ASSERT_FALSE(bin.mouse_reporting_used());
  helper.io()->push_remote_keys(std::string("\x1b[M") + "abc");
  const auto k = bin.bgetch_event(Input::numlock_status_t::NUMBERS);
  EXPECT_NE(COMMAND_MOUSE, k);
  EXPECT_EQ('a', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ('b', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

// Finding 4: a screen opened inside a pause does not take over reporting.
TEST_F(MouseInputTest, Guard_InsidePauseDoesNotOwnReporting) {
  ScopedMouseReporting outer(bout, bin);
  helper.io()->rcaptured();
  {
    ScopedMousePause pause(bout, bin);
    EXPECT_EQ(std::string(kMouseReportingOff), helper.io()->rcaptured());
    {
      ScopedMouseReporting inner(bout, bin);
      EXPECT_FALSE(inner.active());
      EXPECT_TRUE(bin.mouse_reporting_enabled());
      EXPECT_FALSE(bin.mouse_reporting());
    }
    // The inner guard leaving must not send anything or change ownership.
    EXPECT_EQ("", helper.io()->rcaptured());
    EXPECT_TRUE(bin.mouse_reporting_enabled());
  }
  EXPECT_TRUE(bin.mouse_reporting());
  EXPECT_EQ(std::string(kMouseReportingOn), helper.io()->rcaptured());
}

// Nested pauses only send off once and on once.
TEST_F(MouseInputTest, Pause_Nested) {
  ScopedMouseReporting outer(bout, bin);
  helper.io()->rcaptured();
  {
    ScopedMousePause p1(bout, bin);
    {
      ScopedMousePause p2(bout, bin);
      EXPECT_FALSE(bin.mouse_reporting());
    }
    EXPECT_FALSE(bin.mouse_reporting());
    EXPECT_EQ(std::string(kMouseReportingOff), helper.io()->rcaptured());
  }
  EXPECT_TRUE(bin.mouse_reporting());
  EXPECT_EQ(std::string(kMouseReportingOn), helper.io()->rcaptured());
}

// Review: ESC followed by a click.  The second ESC is kept for the next
// read, so the click is parsed whole instead of leaking as text.
TEST_F(MouseInputTest, Bgetch_EscThenSgrClick) {
  ScopedMouseReporting mouse(bout, bin);
  helper.io()->push_remote_keys("\x1b\x1b[<0;10;8Ma");
  EXPECT_EQ(GET_OUT, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(COMMAND_MOUSE, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(10, bin.last_mouse_event().x);
  EXPECT_EQ(8, bin.last_mouse_event().y);
  EXPECT_EQ('a', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

TEST_F(MouseInputTest, Bgetch_EscThenLegacyClick) {
  ScopedMouseReporting mouse(bout, bin);
  std::string keys("\x1b\x1b[M");
  keys.push_back(static_cast<char>(32));
  keys.push_back(static_cast<char>(42));
  keys.push_back(static_cast<char>(37));
  keys += "b";
  helper.io()->push_remote_keys(keys);
  EXPECT_EQ(GET_OUT, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(COMMAND_MOUSE, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(10, bin.last_mouse_event().x);
  EXPECT_EQ(5, bin.last_mouse_event().y);
  EXPECT_EQ('b', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

// ESC followed by an arrow key: the first ESC is returned, and the arrow
// key sequence after it is parsed whole.
TEST_F(MouseInputTest, Bgetch_EscThenArrowKey) {
  helper.io()->push_remote_keys("\x1b\x1b[Ax");
  EXPECT_EQ(GET_OUT, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ(COMMAND_UP, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ('x', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

// Review: while reporting is on, ESC [ M with nothing after it is a
// function key (SCO-style F1), not the start of a legacy mouse report.
TEST_F(MouseInputTest, Bgetch_ScoF1WhileReportingOn) {
  ScopedMouseReporting mouse(bout, bin);
  helper.io()->push_remote_keys("\x1b[M");
  const auto start = std::chrono::steady_clock::now();
  const auto k = bin.bgetch_event(Input::numlock_status_t::NUMBERS);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_NE(COMMAND_MOUSE, k);
  EXPECT_LT(elapsed, std::chrono::milliseconds(900));
  helper.io()->push_remote_keys("abc");
  EXPECT_EQ('a', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ('b', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  EXPECT_EQ('c', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

// Review: a legacy report missing a coordinate byte (a NUL dropped by the
// remote input) does not swallow the next key the caller types.
TEST_F(MouseInputTest, Bgetch_LegacyShortReportDoesNotEatNextKey) {
  ScopedMouseReporting mouse(bout, bin);
  std::string keys("\x1b[M");
  keys.push_back(static_cast<char>(32));
  keys.push_back(static_cast<char>(42));
  helper.io()->push_remote_keys(keys);
  const auto start = std::chrono::steady_clock::now();
  EXPECT_EQ(0, bin.bgetch_event(Input::numlock_status_t::NUMBERS));
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_LT(elapsed, std::chrono::milliseconds(900));
  helper.io()->push_remote_keys("q");
  EXPECT_EQ('q', bin.bgetch_event(Input::numlock_status_t::NUMBERS));
}

// Review: prompts that read raw keys with bgetch() drop a late SGR report.
TEST_F(MouseInputTest, RawBgetch_LateSgrReportDropped) {
  {
    ScopedMouseReporting mouse(bout, bin);
  }
  helper.io()->push_remote_keys("\x1b[<0;12;7Mz");
  // The report is dropped; bgetch() returns 0 (no key), like other ignored input.
  EXPECT_EQ(0, bin.bgetch());
  EXPECT_EQ('z', bin.bgetch());
}

// A late legacy report is dropped by raw bgetch() too.
TEST_F(MouseInputTest, RawBgetch_LateLegacyReportDropped) {
  {
    ScopedMouseReporting mouse(bout, bin);
  }
  std::string late("\x1b[M");
  late.push_back(static_cast<char>(32));
  late.push_back('Y');
  late.push_back('1');
  helper.io()->push_remote_keys(late + "Z");
  EXPECT_EQ(0, bin.bgetch());
  EXPECT_EQ('Z', bin.bgetch());
}

// Raw bgetch() leaves ordinary escape sequences and a bare ESC alone.
TEST_F(MouseInputTest, RawBgetch_NonMouseSequencesKept) {
  {
    ScopedMouseReporting mouse(bout, bin);
  }
  helper.io()->push_remote_keys("\x1b[A\x1bx");
  EXPECT_EQ(ESC, bin.bgetch());
  EXPECT_EQ('[', bin.bgetch());
  EXPECT_EQ('A', bin.bgetch());
  EXPECT_EQ(ESC, bin.bgetch());
  EXPECT_EQ('x', bin.bgetch());
}

// Before mouse reporting was ever used, raw bgetch() does not look ahead.
TEST_F(MouseInputTest, RawBgetch_UntouchedWhenMouseNeverUsed) {
  ASSERT_FALSE(bin.mouse_reporting_used());
  helper.io()->push_remote_keys("\x1b[<0;12;7M");
  EXPECT_EQ(ESC, bin.bgetch());
  EXPECT_EQ('[', bin.bgetch());
}
