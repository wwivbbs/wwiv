/**************************************************************************/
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
#ifndef INCLUDED_COMMON_MOUSE_H
#define INCLUDED_COMMON_MOUSE_H

#include <cstddef>
#include <optional>
#include <string_view>

// Mouse support for remote callers using xterm mouse reporting.
//
// Any full-screen part of the BBS can use this:
//   1. Create a ScopedMouseReporting while the screen is up.  It turns on
//      xterm mouse reporting for remote ANSI callers and turns it off again
//      when it goes out of scope (normal return, hangup, or an exception).
//   2. When Input::bgetch_event() returns COMMAND_MOUSE, read the click from
//      Input::last_mouse_event() and map its screen x/y to whatever the
//      screen shows there.
//   3. Wrap prompts that read raw keys (input_text, pausescr, and the like)
//      in a ScopedMousePause so clicks cannot turn into typed text there.
//
// Mouse reports only arrive while reporting is on.  A stray mouse report
// that arrives at any other time (a click still on its way when reporting
// was turned off, for example) is consumed silently by bgetch_event(), and
// bgetch() drops it for prompts that read raw keys, so nothing leaks into
// menus or prompts.

namespace wwiv::common {

class Input;
class Output;

// One mouse report from the caller's terminal.  x and y are 1-based screen
// columns and rows, the same as Output::goxy uses.
struct mouse_event_t {
  // Raw xterm button code: bits 0-1 are the button (0=left, 1=middle,
  // 2=right, 3=release in the legacy encoding), 4/8/16 are the
  // Shift/Meta/Ctrl modifiers, 32 is motion and 64 is the scroll wheel.
  int button{0};
  int x{0};
  int y{0};
  // True for a press, false for a release.
  bool press{false};
};

// Mouse reporting modes: 1000 = report button press and release,
// 1006 = SGR extended coordinates (ESC [ < b ; x ; y M/m), which works past
// column 223 and says which button was released.
inline constexpr std::string_view kMouseReportingOn = "\x1b[?1000h\x1b[?1006h";
inline constexpr std::string_view kMouseReportingOff = "\x1b[?1006l\x1b[?1000l";

// Largest coordinate or button code accepted; anything bigger is junk.
inline constexpr int kMaxMouseValue = 9999;

// Parses an SGR mouse report.  seq is everything after the ESC, e.g.
// "[<0;10;5M" (left button pressed at column 10, row 5) or "[<0;10;5m"
// (released).  Returns nullopt for anything that is not a complete,
// well formed report.
inline std::optional<mouse_event_t> parse_sgr_mouse_sequence(std::string_view seq) {
  if (seq.size() < 8 || seq[0] != '[' || seq[1] != '<') {
    return std::nullopt;
  }
  const auto final_byte = seq.back();
  if (final_byte != 'M' && final_byte != 'm') {
    return std::nullopt;
  }
  int values[3]{0, 0, 0};
  int idx = 0;
  bool have_digit = false;
  for (size_t i = 2; i + 1 < seq.size(); ++i) {
    const auto c = seq[i];
    if (c >= '0' && c <= '9') {
      values[idx] = values[idx] * 10 + (c - '0');
      if (values[idx] > kMaxMouseValue) {
        return std::nullopt;
      }
      have_digit = true;
    } else if (c == ';') {
      if (!have_digit || idx == 2) {
        return std::nullopt;
      }
      ++idx;
      have_digit = false;
    } else {
      return std::nullopt;
    }
  }
  if (idx != 2 || !have_digit || values[1] < 1 || values[2] < 1) {
    return std::nullopt;
  }
  return mouse_event_t{values[0], values[1], values[2], final_byte == 'M'};
}

// Decodes the three bytes that follow ESC [ M in the legacy (X10/normal)
// mouse encoding, used by terminals that honor mode 1000 but not 1006.
// Each byte is the value plus 32.  A button value of 3 is a release.
inline std::optional<mouse_event_t> decode_legacy_mouse_bytes(int b, int x, int y) {
  if (b < 32 || x < 33 || y < 33 || b > 255 || x > 255 || y > 255) {
    return std::nullopt;
  }
  const int button = b - 32;
  const bool release = (button & 3) == 3 && (button & 64) == 0;
  return mouse_event_t{button, x - 32, y - 32, !release};
}

// True for a plain left button press (modifier keys allowed), not a
// release, drag, or scroll wheel event.
inline bool is_left_button_press(const mouse_event_t& e) noexcept {
  return e.press && (e.button & 3) == 0 && (e.button & (32 | 64 | 128)) == 0;
}

// Turns on mouse reporting for the life of the object, when the caller can
// use it (a remote session with ANSI turned on).  Does nothing if an outer
// guard already owns reporting, even while that reporting is paused, so
// guards nest safely.
class ScopedMouseReporting final {
public:
  ScopedMouseReporting(Output& out, Input& in);
  ~ScopedMouseReporting();
  ScopedMouseReporting(const ScopedMouseReporting&) = delete;
  ScopedMouseReporting& operator=(const ScopedMouseReporting&) = delete;
  ScopedMouseReporting(ScopedMouseReporting&&) = delete;
  ScopedMouseReporting& operator=(ScopedMouseReporting&&) = delete;

  // True if this guard owns the reporting (the outermost guard).
  [[nodiscard]] bool active() const noexcept { return active_; }

private:
  Output& out_;
  Input& in_;
  bool active_{false};
};

// Turns mouse reporting off for the life of the object if it is on, and
// back on afterwards.  Use around prompts that read raw keys.
class ScopedMousePause final {
public:
  ScopedMousePause(Output& out, Input& in);
  ~ScopedMousePause();
  ScopedMousePause(const ScopedMousePause&) = delete;
  ScopedMousePause& operator=(const ScopedMousePause&) = delete;
  ScopedMousePause(ScopedMousePause&&) = delete;
  ScopedMousePause& operator=(ScopedMousePause&&) = delete;

private:
  Output& out_;
  Input& in_;
  bool paused_{false};
};

} // namespace wwiv::common

#endif
