/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)1998-2022, WWIV Software Services             */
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
#include "common/common_events.h"
#include "common/context.h"
#include "common/input.h"
#include "common/ansi_keys.h"
#include "common/mouse.h"
#include "common/output.h"
#include "core/eventbus.h"
#include "core/log.h"
#include "core/scope_exit.h"
#include "core/strings.h"
#include "local_io/keycodes.h"
#include "local_io/local_io.h"
#include "sdk/ansi/ansi.h"

#include <algorithm>
#include <chrono>
#include <string>

using std::chrono::minutes;
using std::chrono::seconds;
using std::chrono::steady_clock;
using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::local::io;
using namespace wwiv::sdk;
using namespace wwiv::strings;

static steady_clock::time_point time_lastchar_pressed;
static void lastchar_pressed() { time_lastchar_pressed = steady_clock::now(); }

static bool so(const SessionContext& sess) { return (sess.effective_sl() == 255); }

void Output::RedrawCurrentLine() {
  if (line_redrawer_) {
    // Redraw in place: an input field is on this row. (SyncTERM sends Ctrl-R
    // after Ctrl-E, so this happens on every Ctrl-E in Input1.)
    outchr('\r');
    line_redrawer_(true);
    flush();
    return;
  }
  const auto line = SaveCurrentLine();
  nl();
  RestoreCurrentLine(line);
}


bool Output::RestoreCurrentLine(const SavedLine& line) {
  if (wherex()) {
    nl();
  }
  if (line_redrawer_) {
    line_redrawer_(false);
    flush();
    return true;
  }
  for (const auto& c : line.line) {
    setc(c.second);
    outchr(c.first, true);
  }
  flush();
  setc(line.color);

  return true;
}

SavedLine Output::SaveCurrentLine() const { return {current_line_, curatr()}; }

void Output::dump() {
  if (sess().ok_modem_stuff()) {
    remoteIO()->purgeIn();
  }
}

int Output::screen_width() const {
  const auto width = user().screen_width();
  if (sess().incom() || !localIO()) {
    return width;
  }
  return std::max(1, std::min(width, localIO()->GetScreenWidth()));
}

int Output::wherex() const {
  const auto x = localIO()->WhereX();
  if (x != x_) {
    VLOG(1) << "x: " << x << " != x_: " << x_;
  }
  return x_;
}

std::chrono::duration<double> Input::key_timeout() const {
  if (so(sess())) {
    return sysop_key_timeout_;
  }
  return non_sysop_key_timeout_;
}

/* This function returns one character from either the local keyboard or
 * remote com port (if applicable).  After 1.5 minutes of inactivity, a
 * beep is sounded.  After 3 minutes of inactivity, the user is hung up.
 */
char Input::getkey(bool allow_extended_input) {
  resetnsp();
  auto beepyet = false;
  lastchar_pressed();

  const auto tv = key_timeout();
  auto tv1 = tv - minutes(1);
  if (tv1 < seconds(10)) {
    tv1 = seconds(10);
  }

  // Since were waiting for a key, reset the # of lines we've displayed since a pause.
  bout.clear_lines_listed();
  while (!sess().hangup()) {
    bus().invoke<CheckForHangupEvent>();
    while (!bkbhit() && !sess().hangup()) {
      // Try to make hangups happen faster.
      if (sess().incom() && sess().ok_modem_stuff() && !remoteIO()->connected()) {
        bus().invoke<HangupEvent>(HangupEvent{hangup_type_t::user_disconnected});
      }
      bus().invoke<CheckForHangupEvent>();
      bus().invoke<ProcessInstanceMessages>();
      bus().invoke<GiveupTimeslices>();
      
      auto dd = steady_clock::now();
      auto diff = dd - time_lastchar_pressed;
      if (diff > tv1 && !beepyet) {
        beepyet = true;
        bout.outchr(CG);
      }
      if (diff > tv) {
        bout.nl();
        bout.outstr("Call back later when you are there.\r\n");
        bus().invoke<HangupEvent>();
      }
    }
    if (const auto ch = bgetch(allow_extended_input)) {
      return ch;
    }
  }
  return 0;
}

void Output::reset() {
  newline = true;
  ansi_->reset();
  curatr(0x07);
  clear_lines_listed();
}


namespace wwiv::common {


// Runs fn, which writes to the screen, without a message from another node
// showing up in the middle of that.
template <typename F> static void without_instance_messages(F fn) {
  bus().invoke<PauseProcessingInstanceMessages>();
  ScopeExit at_exit([] { bus().invoke<ResetProcessingInstanceMessages>(); });
  fn();
}

static char HandleControlKey(const char c, const SessionContext& context, wwiv::sdk::User& user) {
  if (c == CBACKSPACE) {
    return BACKSPACE;
  }
  if (!bin.okskey()) {
    return c;
  }
  switch (c) {
  case CA: // CTRL-A
  case CD: // CTRL-D
  case CF: // CTRL-F
    if (context.okmacro() && !bin.charbufferpointer_) {
      static constexpr int MACRO_KEY_TABLE[] = {0, 2, 0, 0, 0, 0, 1};
      const auto macroNum = MACRO_KEY_TABLE[static_cast<int>(c)];
      to_char_array(bin.charbuffer, user.macro(macroNum));
      const auto nextchar = bin.charbuffer[0];
      if (nextchar) {
        bin.charbufferpointer_ = 1;
      }
      return nextchar;
    }
    break;
  case CT: // CTRL - T
    without_instance_messages([] { bus().invoke<DisplayTimeLeft>(); });
    break;
  case CU: // CTRL-U
    without_instance_messages([] {
      const auto line = bout.SaveCurrentLine();
      bout.ansic(0);
      bout.nl(2);
      bus().invoke<DisplayMultiInstanceStatus>();
      bout.nl();
      bout.RestoreCurrentLine(line);
    });
    break;
  case 18: // CR
    bout.RedrawCurrentLine();
    break;
  case CL: // CTRL - L
    if (so(context)) {
      without_instance_messages([] { bus().invoke<ToggleInvisble>(); });
    }
    break;
  case CN: // CTRL - N
    without_instance_messages([] { bus().invoke<ToggleAvailable>(); });
    break;
  case CY:
    user.toggle_flag(User::pauseOnPage);
    break;
  default:
    return c;
  }
  // Nothing to do here.
  return 0;
}

/* This function checks both the local keyboard, and the remote terminal
 * (if any) for input.  If there is input, the key is returned.  If there
 * is no input, a zero is returned.  Function keys hit are interpreted as
 * such within the routine and not returned.
 */
char Input::bgetch(bool allow_extended_input) {
  char ch = 0;

  if (has_pushed_back_input()) {
    ch = static_cast<char>(pushed_back_input_.front());
    pushed_back_input_.pop_front();
    bin.SetLastKeyLocal(false);
    if (ch == ESC && mouse_reporting_used_ && mouse_filter_depth_ == 0 &&
        drop_mouse_report_after_escape()) {
      return 0;
    }
    if (!allow_extended_input) {
      return HandleControlKey(ch, sess(), user());
    }
    return ch;
  }
  if (charbufferpointer_) {
    if (!charbuffer[charbufferpointer_]) {
      charbufferpointer_ = 0;
      charbuffer[0] = 0;
    } else {
      if (charbuffer[charbufferpointer_] == CC) {
        charbuffer[charbufferpointer_] = CP;
      }
      return charbuffer[charbufferpointer_++];
    }
  }
  if (localIO()->KeyPressed()) {
    ch = localIO()->GetChar();
    bin.SetLastKeyLocal(true);
    if (!allow_extended_input) {
      if (!ch) {
        ch = localIO()->GetChar();
        bus().invoke<HandleSysopKey>(HandleSysopKey{static_cast<uint8_t>(ch)});
        ch = static_cast<char>(((ch == F10) || (ch == CF10)) ? 2 : 0);
      }
    }
    lastchar_pressed();
  } else if (sess().incom() && bkbhitraw()) {
    ch = bgetchraw();
    bin.SetLastKeyLocal(false);
    // Prompts that read raw keys (pausescr, onek, and the like) do not
    // parse escape sequences, so a click that was still on its way when
    // mouse reporting was turned off would show up as ESC followed by
    // typed text.  Drop such reports here.  bgetch_event() parses reports
    // itself, so it turns this off while it reads.
    if (ch == ESC && mouse_reporting_used_ && mouse_filter_depth_ == 0 &&
        drop_mouse_report_after_escape()) {
      return 0;
    }
  }

  // ANSI-BBS / SyncTERM Backspace is 0x08. Remember it so a later 0x7F
  // (their Delete key) can be translated to COMMAND_DELETE.
  if (ch == BACKSPACE && !last_key_local_) {
    remote_sent_bs_ = true;
  }
  if (!allow_extended_input) {
    return HandleControlKey(ch, sess(), user());
  }

  return ch;
}

char Input::bgetchraw() {
  if (sess().ok_modem_stuff() && nullptr != remoteIO()) {
    if (remoteIO()->incoming()) {
      return static_cast<char>(remoteIO()->getW());
    }
    if (localIO()->KeyPressed()) {
      return static_cast<char>(localIO()->GetChar());
    }
  }
  return 0;
}

bool Input::bkbhitraw() {
  if (sess().ok_modem_stuff()) {
    return remoteIO()->incoming() || localIO()->KeyPressed();
  }
  return localIO()->KeyPressed();
}

bool Input::bkbhit() {
  if (has_pushed_back_input() || localIO()->KeyPressed() || (sess().incom() && bkbhitraw()) ||
      (charbufferpointer_ && charbuffer[charbufferpointer_])) {
    return true;
  }
  return false;
}

// CSI/SS3 introducers used by bgetch_handle_escape.
#define OB ('[')
#define O ('O')

static int get_numpad_command(int key) {
  switch (key) {
  case '8': return COMMAND_UP;
  case '4': return COMMAND_LEFT;
  case '2': return COMMAND_DOWN;
  case '6': return COMMAND_RIGHT;
  case '0': return COMMAND_INSERT;
  case '.': return COMMAND_DELETE;
  case '9': return COMMAND_PAGEUP;
  case '3': return COMMAND_PAGEDN;
  case '7': return COMMAND_HOME;
  case '1': return COMMAND_END;
  }
  return 0;
}


int Input::bgetch_event(numlock_status_t numlock_mode) {
  return bgetch_event(numlock_mode, [](bgetch_timeout_status_t, int) {});
}

void Input::push_back_input(const std::vector<int>& bytes) {
  for (auto it = bytes.rbegin(); it != bytes.rend(); ++it) {
    if (*it > 0 && *it <= 255) {
      pushed_back_input_.push_front(static_cast<unsigned char>(*it));
    }
  }
}

bool Input::drop_mouse_report_after_escape() {
  // Only look when something is already waiting: a mouse report arrives as
  // one burst, and a bare ESC must not be delayed waiting for more.
  const auto waiting = [this]() {
    return has_pushed_back_input() || (remoteIO() != nullptr && remoteIO()->incoming());
  };
  if (!waiting()) {
    return false;
  }
  // Bytes read so far, put back if this is not a mouse report.
  std::vector<int> seen;
  const auto read_byte = [this, &seen]() -> int {
    int c = -1;
    if (has_pushed_back_input()) {
      c = pushed_back_input_.front();
      pushed_back_input_.pop_front();
    } else if (remoteIO() != nullptr && remoteIO()->incoming()) {
      c = remoteIO()->getW();
    }
    if (c >= 0) {
      seen.push_back(c);
    }
    return c;
  };
  // Waits briefly for the rest of a report that has started to arrive.
  const auto read_byte_wait = [this, &read_byte]() -> int {
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(250)) {
      if (has_pushed_back_input() || (remoteIO() != nullptr && remoteIO()->incoming())) {
        return read_byte();
      }
      if (sess().hangup()) {
        return -1;
      }
      bus().invoke<GiveupTimeslices>();
    }
    return read_byte();
  };
  const auto not_mouse = [this, &seen]() {
    push_back_input(seen);
    return false;
  };

  const auto intro = read_byte();
  if (intro != '[') {
    return not_mouse();
  }
  const auto kind = read_byte_wait();
  if (kind == '<') {
    // SGR report: ESC [ < b ; x ; y M or m.
    for (auto i = 0; i < 32; ++i) {
      const auto c = read_byte_wait();
      if (c < 0) {
        return not_mouse();
      }
      if (c == 'M' || c == 'm') {
        return parse_sgr_mouse_sequence(std::string_view(
                   std::string(seen.begin(), seen.end()))).has_value() || not_mouse();
      }
      if (!((c >= '0' && c <= '9') || c == ';')) {
        return not_mouse();
      }
    }
    return not_mouse();
  }
  if (kind == 'M') {
    // Legacy report: ESC [ M and three bytes, which follow right away.
    // With nothing after it, this is a function key (SCO-style F1).
    const auto start = std::chrono::steady_clock::now();
    while (!has_pushed_back_input() && !(remoteIO() != nullptr && remoteIO()->incoming())) {
      if (sess().hangup() ||
          std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(250)) {
        return not_mouse();
      }
      bus().invoke<GiveupTimeslices>();
    }
    for (auto i = 0; i < 3; ++i) {
      if (read_byte_wait() < 0) {
        // Incomplete; drop what arrived rather than leak it as text.
        return true;
      }
    }
    return true;
  }
  return not_mouse();
}

int Input::bgetch_handle_escape(int key) {
  set_mouse_filter_enabled(false);
  const auto restore_filter = finally([this] { set_mouse_filter_enabled(true); });

  // True if a byte arrives (or is already waiting) within timeout.
  const auto wait_for_input = [this](std::chrono::milliseconds timeout) -> bool {
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < timeout) {
      bus().invoke<CheckForHangupEvent>();
      if (sess().hangup()) {
        return false;
      }
      if (has_pushed_back_input() || bkbhitraw()) {
        return true;
      }
      bus().invoke<GiveupTimeslices>();
    }
    return has_pushed_back_input() || bkbhitraw();
  };

  // Read one more byte of an ESC sequence, waiting up to one second.
  // Returns -1 on timeout or hangup.
  const auto read_next = [this]() -> int {
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(1)) {
      bus().invoke<CheckForHangupEvent>();
      if (sess().hangup()) {
        return -1;
      }
      if (has_pushed_back_input()) {
        const auto c = static_cast<int>(pushed_back_input_.front());
        pushed_back_input_.pop_front();
        return c;
      }
      if (bkbhitraw()) {
        // getkey returns char, which is signed, so bytes >= 0x80 (legacy
        // mouse coordinates past column 95, for example) come back
        // negative.  Return them as 0..255 so only a timeout is < 0.
        return static_cast<unsigned char>(getkey(true));
      }
      bus().invoke<GiveupTimeslices>();
    }
    return -1;
  };

  auto is_csi_final = [](int c) { return c >= 0x40 && c <= 0x7E; };

  std::string seq;
  key = read_next();
  if (key < 0) {
    return GET_OUT; // bare ESC
  }
  if (key == ESC) {
    // ESC followed by another ESC, for example ESC pressed just before a
    // click (ESC ESC [ < ...).  Keep the second ESC for the next read so
    // the sequence after it is parsed whole instead of leaking as text.
    push_back_input({ESC});
    return GET_OUT;
  }
  if (key != OB && key != O) {
    return GET_OUT;
  }
  seq.push_back(static_cast<char>(key));

  key = read_next();
  if (key < 0) {
    return GET_OUT;
  }
  // A second '[' or 'O' shows up on some terminals; keep the existing
  // behaviour of skipping it before the payload.
  if (key == OB || key == O) {
    seq.push_back(static_cast<char>(key));
    key = read_next();
    if (key < 0) {
      return GET_OUT;
    }
  }
  seq.push_back(static_cast<char>(key));

  // Parameter bytes are 0x30-0x3F (digits, ';', '?', '<'). Keep reading
  // until a CSI final byte so trailing '~' (and modifiers like "3;2~") are
  // consumed instead of leaking into the next keypress.  The limit is long
  // enough for an SGR mouse report on a very wide screen.
  while (!is_csi_final(static_cast<unsigned char>(seq.back()))) {
    key = read_next();
    if (key < 0) {
      return 0; // incomplete CSI; do not treat as ESC
    }
    seq.push_back(static_cast<char>(key));
    if (seq.size() > 32) {
      return 0;
    }
  }

  // Older mouse report: ESC [ M then three raw bytes, from a terminal that
  // honors mode 1000 but not 1006.
  if (seq.size() == 2 && seq[0] == OB && seq[1] == 'M') {
    if (mouse_reporting()) {
      // The three bytes of a report are already on their way, so wait only
      // briefly for each.  A function key that sends ESC [ M (SCO-style F1)
      // has nothing after it and keeps its usual meaning.
      if (!wait_for_input(std::chrono::milliseconds(250))) {
        return parse_ansi_escape_sequence(seq);
      }
      // Read with bgetchraw() rather than getkey(), which skips a 0 byte
      // and would keep waiting.  A terminal sends 0 for a coordinate past
      // 223; decode_legacy_mouse_bytes rejects it.  (Outside binary mode
      // the remote input drops NULs, so a missing byte can still not be
      // recovered; the short wait limits how long we wait for it.)
      const auto read_report_byte = [this, &wait_for_input]() -> int {
        if (has_pushed_back_input()) {
          const auto c = static_cast<int>(pushed_back_input_.front());
          pushed_back_input_.pop_front();
          return c;
        }
        if (!wait_for_input(std::chrono::milliseconds(250))) {
          return -1;
        }
        return static_cast<unsigned char>(bgetchraw());
      };
      const auto b = read_report_byte();
      const auto x = b < 0 ? -1 : read_report_byte();
      const auto y = x < 0 ? -1 : read_report_byte();
      if (y < 0) {
        return 0;
      }
      if (const auto e = decode_legacy_mouse_bytes(b, x, y)) {
        last_mouse_event_ = *e;
        return COMMAND_MOUSE;
      }
      return 0;
    }
    // Reporting is off, but this session turned it on at some point, so
    // the terminal may still be sending a click it made just before the
    // "off" reached it.  A late report's three bytes are already on their
    // way, so wait only briefly for each; a function key that sends
    // ESC [ M (SCO-style F1) with nothing after it is left alone.
    if (mouse_reporting_used()) {
      if (!wait_for_input(std::chrono::milliseconds(250))) {
        return parse_ansi_escape_sequence(seq);
      }
      read_next(); // button byte, not needed since the report is dropped
      const auto x = wait_for_input(std::chrono::milliseconds(250)) ? read_next() : -1;
      const auto y = x >= 0 && wait_for_input(std::chrono::milliseconds(250)) ? read_next() : -1;
      if (y < 0) {
        return 0;
      }
      // Dropped either way: reporting is off.
      return 0;
    }
  }

  // SGR mouse report: ESC [ < b ; x ; y M (press) or m (release).  Always
  // consume it; only report it while a screen has mouse reporting on, so a
  // late report after the screen closed is dropped instead of typed.
  if (seq.size() > 1 && seq[0] == OB && seq[1] == '<') {
    if (const auto e = parse_sgr_mouse_sequence(seq); e && mouse_reporting()) {
      last_mouse_event_ = *e;
      return COMMAND_MOUSE;
    }
    return 0;
  }
  return parse_ansi_escape_sequence(seq);
}

int Input::bgetch_handle_key_translation(int key, numlock_status_t numlock_mode) {
  if (key == CBACKSPACE) {
    // 0x7F is Backspace on xterm/PuTTY/Linux, Delete on SyncTERM/ANSI-BBS
    // once a remote 0x08 (their Backspace) has been seen this session.
    return translate_cbackspace(!IsLastKeyLocal() && remote_sent_bs_);
  }
  if (key == CV) {
    return COMMAND_INSERT;
  }
  if (key == RETURN || key == CL) {
    return EXECUTE;
  }
  if ((key == 0 || key == 224) && localIO()->KeyPressed()) {
    // 224 is E0. See https://msdn.microsoft.com/en-us/library/078sfkak(v=vs.110).aspx
    return localIO()->GetChar() + 256;
  }
  if (numlock_mode == numlock_status_t::NOTNUMBERS) {
    if (const auto ret = get_numpad_command(key); ret)
      return ret;
  }
  if (key < 127) {
    return HandleControlKey(static_cast<char>(key), sess(), user());
  }
  return key;
}

int Input::bgetch_event(numlock_status_t numlock_mode, bgetch_callback_fn cb) {
  return bgetch_event(numlock_mode, std::chrono::hours(24), cb);
}

int Input::bgetch_event(numlock_status_t numlock_mode, std::chrono::duration<double> idle_time,
                 bgetch_callback_fn cb) {
  bus().invoke<UpdateTimeLeft>(UpdateTimeLeft{true});
  resetnsp();
  lastchar_pressed();
  bout.clear_lines_listed();


  auto beepyet{false};
  const auto tv = key_timeout();
  const auto tv1 = tv - std::chrono::minutes(1);
  bool once = true;

  while (true) {
    bus().invoke<CheckForHangupEvent>();
    if (sess().hangup()) {
      return 0;
    }
    auto dd = steady_clock::now();
    auto diff = dd - time_lastchar_pressed;
    if (diff > tv1 && !beepyet) {
      beepyet = true;
      bout.outchr(CG);
      cb(bgetch_timeout_status_t::WARNING, 60);
    }
    if (diff > tv) {
      bout.nl();
      bout.outstr("Call back later when you are there.\r\n");
      bus().invoke<HangupEvent>();
      return 0;
    }
    if (once && diff > idle_time) {
      once = false;
      cb(bgetch_timeout_status_t::IDLE, 0);
    }

    if (!has_pushed_back_input() && !bkbhitraw() && !localIO()->KeyPressed()) {
      bus().invoke<GiveupTimeslices>();
      continue;
    }
    if (beepyet) {
      cb(bgetch_timeout_status_t::CLEAR, 0);
    }

    if (has_pushed_back_input()) {
      const auto key = static_cast<int>(pushed_back_input_.front());
      pushed_back_input_.pop_front();
      SetLastKeyLocal(false);
      return key == ESC ? bgetch_handle_escape(key)
               : bgetch_handle_key_translation(key, numlock_mode);
    }
    if (!sess().incom() || localIO()->KeyPressed()) {
      // Check for local keys
      return bgetch_handle_key_translation(localIO()->GetChar(), numlock_mode);
    }
    if (bkbhitraw()) {
      set_mouse_filter_enabled(false);
      const auto key = static_cast<int>(getkey(true));
      set_mouse_filter_enabled(true);
      return key == ESC ? bgetch_handle_escape(key)
               : bgetch_handle_key_translation(key, numlock_mode);
    }
  }
}

} // namespace wwiv::common
