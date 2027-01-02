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
#include "common/output.h"

#include "common/common_events.h"
#include "common/input.h"
#include "common/macro_context.h"
#include "core/eventbus.h"
#include "core/file.h"
#include "core/strings.h"
#include "fmt/printf.h"
#include "local_io/keycodes.h"
#include "sdk/ansi/ansi.h"
#include "sdk/ansi/localio_screen.h"
#include "sdk/ansi/makeansi.h"
#include <algorithm>
#include <cctype>
#include <string>

using namespace std::chrono;
using namespace wwiv::common;
using namespace wwiv::local::io;
using namespace wwiv::os;
using namespace wwiv::strings;
using namespace wwiv::sdk::ansi;

// static global "bout"
Output bout;

static constexpr char BBS_STR_INI[] = "bbs.str.ini";

Output::Output() = default;

Language& Output::lang() {
  if (!lang_) {
    auto mi = wwiv::core::FilePath(context().session_context().dirs().current_menu_directory(),
                                   BBS_STR_INI);
    auto gi =
        wwiv::core::FilePath(context().session_context().dirs().gfiles_directory(), BBS_STR_INI);
    lang_ = std::make_unique<Language>(mi, gi);
  }
  DCHECK(lang_);
  return *lang_;
}

Output::~Output() = default;

static bool okansi(const wwiv::sdk::User& user) {
  return user.ansi();
}

void Output::SetLocalIO(LocalIO* local_io) {
  screen_ = std::make_unique<LocalIOScreen>(local_io);
  AnsiCallbacks cb;
  cb.move_ = [&](int /* x */, int /* y */) { ansi_movement_occurred_ = true; };
  ansi_ = std::make_unique<Ansi>(screen_.get(), cb, static_cast<uint8_t>(0x07));

  IOBase::SetLocalIO(local_io);
  // Reset the curatr_provider on local_io since screen resets it.
  localIO()->set_curatr_provider(this);

  // This is kinda a hack to do it here, but the constructor is too early.  By
  // this point the system is started up, bout created, and also all other global
  // static objects have been constructed.
  // If this is a problem, we can make a new method to do this and have the bbs,
  // fsed, etc all call it after setting the LocalIO.
  core::bus().add_handler<UpdateMenuSet>([this](const UpdateMenuSet& u) {
    if (current_menu_set_ != u.name) {
      current_menu_set_ = u.name;
      // Reload language support.
      auto mi = core::FilePath(context().session_context().dirs().current_menu_directory(),
                               BBS_STR_INI);
      auto gi = core::FilePath(context().session_context().dirs().gfiles_directory(),
                               BBS_STR_INI);
      lang_ = std::make_unique<Language>(mi, gi);
    }
  });
}

void Output::ansic(int wwiv_color) {
  const auto saved_x{x_};
  outstr(MakeColor(wwiv_color));
  x_ = saved_x;
}

void Output::ResetColors() {
  const auto saved_x{x_};
  // ANSI Clear Attributes String
  outstr("\x1b[0m");
  x_ = saved_x;
}

void Output::goxy(int x, int y) {
  if (okansi(user())) {
    // Don't get Y get too big or mTelnet will not be happy
    y = std::min<int>(y, sess().num_screen_lines());
    outstr(StrCat("\x1b[", y, ";", x, "H"));
  }
  x_ = x;
}

void Output::Up(int num) {
  if (num == 0) {
    return;
  }
  std::ostringstream ss;
  ss << "\x1b[";
  if (num > 1) {
    ss << num;
  }
  ss << "A";
  outstr(ss.str());
}

void Output::Down(int num) {
  if (num == 0) {
    return;
  }
  std::ostringstream ss;
  ss << "\x1b[";
  if (num > 1) {
    ss << num;
  }
  ss << "B";
  outstr(ss.str());
}

void Output::Left(int num) {
  const auto saved_x = x_;
  if (num == 0) {
    return;
  }
  std::ostringstream ss;
  ss << "\x1b[";
  if (num > 1) {
    ss << num;
  }
  ss << "D";
  outstr(ss.str());
  x_ = std::max<int>(0, saved_x - num);
}

void Output::Right(int num) {
  const auto saved_x{x_};
  if (num == 0) {
    return;
  }
  std::ostringstream ss;
  ss << "\x1b[";
  if (num > 1) {
    ss << num;
  }
  ss << "C";
  outstr(ss.str());
  x_ = std::max<int>(0, saved_x + num);

}

void Output::SavePosition() {
  outstr("\x1b[s");
}

void Output::RestorePosition() {
  outstr("\x1b[u");
  // xterm, PuTTY and xterm.js (the web terminal) treat CSI u like DECRC and
  // also restore the colors that were active at CSI s. SyncTERM and ANSI.SYS
  // restore only the position. Re-send the current color so the terminal
  // matches curatr() either way; otherwise text written after a restore (for
  // example the caller's typing and Backspace in Input1's blue input field)
  // comes out in the stale color, and the input field looks like it does not
  // track the cursor.
  if (okansi(user())) {
    const auto saved_x{x_};
    const auto attr = curatr();
    // Passing a different "current" attribute forces makeansi to emit a
    // full reset plus foreground, background and intensity.
    outstr(makeansi(attr, attr ^ 0x88));
    x_ = saved_x;
  }
}

void Output::nl(int num_lines) {
  if (num_lines == 0) {
    return;
  }
  for (auto i = 0; i < num_lines; i++) {
    outstr("\r\n");
    core::bus().invoke(ProcessInstanceMessages{});
  }
  x_ = 0;
}

void Output::bs() {
  if (okansi(user())) {
    Left(1);
    outchr(' ');
    Left(1);
  } else {
    outstr("\b \b");
  }
}


void Output::setc(wwiv::sdk::Color c) {
  setc(static_cast<uint8_t>(c));
}

void Output::setc(int c) {
  outstr(MakeSystemColor(c));
}

std::string Output::MakeColor(int wwiv_color) {
  const auto c = user().color(wwiv_color);
  if (c == curatr()) {
    return "";
  }

  needs_color_reset_at_newline_ = true;
  return MakeSystemColor(c);
}

std::string Output::MakeSystemColor(int c) const {
  if (!okansi(user())) {
    return "";
  }
  return makeansi(c, curatr());
}

std::string Output::MakeSystemColor(sdk::Color color) const {
  return MakeSystemColor(static_cast<uint8_t>(color));
}

void Output::litebar(const std::string& msg) {
  const auto len = user().screen_width() - 2;
  if (okansi(user())) {
    outstr(fmt::format("|17|15 {:<{}}|#0\r\n\n", msg, len));
  }
  else {
    print("|#5 {}|#0\r\n\n", msg);
  }
}

void Output::backline() {
  ansic(0);
  outchr(SPACE);
  for (auto i = wherex() + 1; i >= 0; i--) {
    this->bs();
  }
}

/**
 * Clears the local and remote screen using ANSI (if enabled), otherwise DEC 12
 */
void Output::cls() {
  // Adding color 0 so previous color would not be picked up. #1245
  ansic(0);  
  if (okansi(user())) {
    outstr("\x1b[2J");
    goxy(1, 1);
  } else {
    outchr(CL);
  }
  clear_lines_listed();
}

/**
 * Clears the current line to the end.
 */
void Output::clreol(int ct) {
  const auto saved_x{x_};
  if (okansi(user())) {
    if (ct == 0) {
      outstr("\x1b[K");
    } else {
      print("\x1b[{}K", ct);
    }
  }
  x_ = saved_x;
}

void Output::clear_whole_line() {
  outchr('\r');
  clreol();
}

void Output::mpl(int length) {
  if (!okansi(user())) {
    return;
  }
  ansic(4);
  outstr(std::string(length, ' '));
  Left(length);
}

int Output::PutsXY(int x, int y, const std::string& text) {
  goxy(x, y);
  return outstr(text);
}

int Output::PutsXYSC(int x, int y, int a, const std::string& text) {
  goxy(x, y);
  setc(a);
  return outstr(text);
}

int Output::PutsXYA(int x, int y, int color, const std::string& text) {
  goxy(x, y);
  ansic(color);
  return outstr(text);
}

void Output::do_movement(const Interpreted& r) {
  if (r.left) {
    Left(r.left);
  }
  if (r.right) {
    Right(r.right);
  }
  if (r.up) {
    Up(r.up);
  }
  if (r.down) {
    Down(r.down);
  }
  if (r.x != -1 && r.y != -1) {
    goxy(r.x, r.y);
  }
  if (r.clreol) {
    clreol();
  }
  if (r.clrbol) {
    clreol();
  }
  if (r.cls) {
    cls();
  }
  if (r.nl) {
    nl(r.nl);
  }
}

template <typename T>
static int pipecode_int(T& it, const T end, int num_chars) {
  std::string s;
  while (it != end && num_chars-- > 0 && std::isdigit(static_cast<uint8_t>(*it))) {
    s.push_back(*it);
    ++it; 
  }
  return to_number<int>(s);
}

int Output::pl(const std::string& text) {
  const auto ret = outstr(text);
  nl();
  return ret;
}

int Output::outstr(const std::string& text) {
  core::bus().invoke<CheckForHangupEvent>();
  if (text.empty() || sess().hangup()) {
    return 0;
  }
  auto& ctx = macro_context_provider_();

  auto it = std::cbegin(text);
  const auto fin = std::cend(text);
  const auto start_time = system_clock::now();
  auto num_written = 0;
  const auto cps = sess().bps() / 10;
  while (it != fin) {
    if (cps > 0) {
      while (duration_cast<milliseconds>(system_clock::now() - start_time).count() <
             (num_written * 1000 / cps)) {
        flush();
        os::sleep_for(milliseconds(10));
      }
    }

    // pipe codes.
    if (*it == '|') {
      ++it;
      if (it == fin) {
        num_written += outchr('|', true);
        break;
      }
      if (std::isdigit(*it)) {
        if (const auto color = pipecode_int(it, fin, 2); color < 16) {
          setc(color | (curatr() & 0xf0));
        } else {
          const auto bg = static_cast<uint8_t>(color << 4);
          const uint8_t fg = curatr() & 0x0f;
          setc(bg | fg);
        }
      } else if (*it == '@' || *it == '{' || *it == '[') {
        if (auto r = ctx.interpret(it, fin); r.cmd == interpreted_cmd_t::text) {
          // Don't use bout here since we can loop.
          if (r.needs_reinterpreting) {
            num_written += outstr(r.text);
          } else {
            for (const auto rich : r.text) {
              num_written += outchr(rich, true);
            }
          }
        } else if (r.cmd == interpreted_cmd_t::movement) {
          do_movement(r);
        }
      } else if (*it == '#') {
        ++it;
        const auto color = pipecode_int(it, fin, 1);
        ansic(color);
      } else {
        num_written += outchr('|', true);
      }
    }
    else if (*it == CC) {
      ++it;
      if (it == fin) {
        num_written += outchr(CC, true);
        break;
      }
      if (const unsigned char c = *it++; c >= SPACE && c <= 126) {
        ansic(c-'0');
      }
    }
    else if (*it == CO) {
      ++it;
      if (it == fin) {
        num_written += outchr(CO, true);
        break;
      }
      ++it;
      if (it == fin) {
        num_written += outchr(CO, true);
        break;
      }
      auto s = ctx.interpret_macro_char(*it++);
      num_written += outstr(s);
    } else if (it == fin) { 
      break; 
    }
    else { 
      num_written += outchr(*it++, true);
    }
  }

  flush();
  return num_written;
}

// This one does a newline.  Since it used to be pla. Should make
// it consistent.
int Output::bpla(const std::string& text, bool *abort) {
  bool dummy;
  const auto ret = outstr(text, abort, &dummy);
  if (!bin.checka(abort, &dummy)) {
    nl();
  }
  return ret;
}

// This one doesn't do a newline. (used to be osan)
int Output::outstr(const std::string& text, bool *abort, bool *next) {
  core::bus().invoke<CheckForHangupEvent>();
  if (bin.checka(abort, next)) {
    return 0;
  }
  return outstr(text);
}

void Output::move_up_if_newline(int num_lines) {
  if (okansi(user()) && !newline) {
    Up(num_lines);
  }
}

/**
 * Displays the text in the strings file referred to by key.
 */
int Output::str(const std::string& key) {
  // Process arguments
  const auto format_str = lang().value(key);
  return outstr(format_str);
}

void Output::back_outstr(const std::string& text, int color, duration<double> char_dly, duration<double> string_dly) {
  ansic(color);
  sleep_for(char_dly);
  for (const auto ch : text) {
    outchr(ch);
    sleep_for(char_dly);
  }

  sleep_for(string_dly);
  for (int i = 0; i < stl::size_int(text); i++) {
    bs();
    sleep_for(5ms);
  }  
}

void Output::rainbow(const std::string& text) {
  int c = 0;
  for (char ch : text) {
    ansic(c++);
    outchr(ch, true);
    c %= 8;
  }
  flush();
}

void Output::spin_outstr(const std::string& text, int color) {
  if (!okansi(user())) {
    outstr(text);
    return;
  }
  ansic(color);
  const auto dly = milliseconds(30);
  for (const auto ch : text) {
    sleep_for(dly);
    outchr('/', false);
    Left(1);
    sleep_for(dly);
    outchr('-', false);
    Left(1);
    sleep_for(dly);
    outchr('\\', false);
    Left(1);
    sleep_for(dly);
    outchr('|', false);
    Left(1);
    sleep_for(dly);
    outchr(ch);
  }
}

/**
 * This function outoutstr one character to the screen, and if output to the
 * com port is enabled, the character is output there too.  ANSI graphics
 * are also trapped here, and the ansi function is called to execute the
 * ANSI codes
 */
int Output::outchr(char c, bool use_buffer) {
  int displayed = 0;

  if (c != '\r' && c != '\n') {
    // Something other than a blank line follows a .six pause, so a later
    // pausescr() is a new pause.
    sess().sixel_pause_pending(false);
  }

  if (c == SOFTRETURN && needs_color_reset_at_newline_) {
    ansic(0);
    needs_color_reset_at_newline_ = false;
  }

  if (sess().outcom() && c != TAB) {
    if (c == SOFTRETURN) {
      // Always send CR before LF, so text with bare LFs (e.g. .pro or .msg
      // files copied from a Unix BBS) doesn't stair-step on the caller's
      // terminal. An extra CR after one already sent is harmless.
      rputch('\r', use_buffer);
      rputch('\n', use_buffer);
    } else {
      rputch(c, use_buffer);
    }
    displayed = 1;
  }
  if (c == TAB) {
    const auto screen_pos = wherex();
    for (auto i = screen_pos; i < (((screen_pos / 8) + 1) * 8); i++) {
      displayed += outchr(SPACE);
    }
  } else {
    displayed = 1;
    // Pass through to SDK ansi interpreter.
    const auto last_state = ansi_->state();
    ansi_->write(c);

    if (ansi_->state() == wwiv::sdk::ansi::AnsiMode::not_in_sequence &&
        last_state == wwiv::sdk::ansi::AnsiMode::not_in_sequence) {
      // Only add to the current line if we're not in an ansi sequence.
      // Otherwise we get gibberish ansi strings that will be displayed
      // raw to the user.
      current_line_.emplace_back(c, static_cast<uint8_t>(curatr()));
    }

    const auto screen_width = user().screen_width();
    if (c == BACKSPACE) {
      --x_;  
      if (x_ < 0) {
        x_ = screen_width - 1;
      }
    } else {
      ++x_;
    }
    // Wrap at screen_width
    if (x_ >= static_cast<int>(screen_width)) {
      x_ %= screen_width;
    }
    if (c == '\r') {
      x_ = 0;
    }
    if (c == SOFTRETURN) {
      current_line_.clear();
      x_ = 0;
      lines_listed_++;
      // change Build3 + 5.0 to fix message read.
      const auto ll = lines_listed();
      if (const auto num_sclines = sess().num_screen_lines() - 1; ll >= num_sclines) {
        if (user().pause()) {
          bout.pausescr();
        }
        bout.clear_lines_listed();   // change Build3
      }
    }
  }

  return displayed;
}


/* This function outoutstr a string to the com port.  This is mainly used
 * for modem commands
 */
void Output::rputs(const std::string& text) {
  // Rushfan fix for COM/IP weirdness
  if (sess().ok_modem_stuff()) {
    remoteIO()->write(text.c_str(), wwiv::stl::size_int(text));
  }
}

void Output::flush() {
  if (!outchr_buffer_.empty()) {
    remoteIO()->write(outchr_buffer_.c_str(), stl::size_int(outchr_buffer_));
    outchr_buffer_.clear();
  }
}

void Output::rputch(char ch, bool use_buffer_) {
  if (!sess().ok_modem_stuff() || remoteIO() == nullptr) {
    return;
  }
  if (use_buffer_) {
    if (outchr_buffer_.size() > 1024) {
      flush();
    }
    outchr_buffer_.push_back(ch);
  } else if (!outchr_buffer_.empty()) {
    // If we have stuff in the buffer, and now are asked
    // to send an unbuffered character, we must send the
    // contents of the buffer 1st.
    outchr_buffer_.push_back(ch);
    flush();
  }
  else {
    remoteIO()->put(ch);
  }
}

namespace wwiv::common {

std::vector<std::string> wrap_with_label(const std::string& label, const std::string& text,
                                         int screen_width) {
  if (screen_width <= 0) {
    screen_width = 80;
  }
  const auto label_width = size_without_colors(label);
  // The pipe color codes in the label, as "|#2" or "|09", in order.
  std::string colors;
  const auto is_digit = [](char c) { return std::isdigit(static_cast<uint8_t>(c)) != 0; };
  for (std::string::size_type i = 0; i + 2 < label.size(); ++i) {
    if (label[i] == '|' && (label[i + 1] == '#' || is_digit(label[i + 1])) &&
        is_digit(label[i + 2])) {
      colors.append(label, i, 3);
      i += 2;
    }
  }
  const auto indent = StrCat(colors, std::string(label_width, ' '));
  const auto text_width = std::max(20, screen_width - 1 - label_width);

  std::vector<std::string> lines;
  for (const auto& line : WordWrap(text, text_width)) {
    lines.push_back(StrCat(lines.empty() ? label : indent, line));
  }
  if (lines.empty()) {
    lines.push_back(label);
  }
  return lines;
}

void print_wrapped(Output& out, int screen_width, const std::string& label,
                   const std::string& text) {
  for (const auto& line : wrap_with_label(label, text, screen_width)) {
    out.outstr(StrCat(line, "\r\n"));
  }
}

} // namespace wwiv::common
