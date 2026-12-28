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
#include "bbs/bbsutl.h"

#include "bbs/bbs.h"
#include "bbs/interpret.h"
#include "bbs/utility.h"
#include "common/context.h"
#include "common/datetime.h"
#include "common/input.h"
#include "common/output.h"
#include "common/terminal_caps.h"
#include "core/stl.h"
#include "core/strings.h"
#include "local_io/keycodes.h"
#include "sdk/config.h"
#include "sdk/user.h"
#include <chrono>
#include <string>

using std::chrono::seconds;
using std::chrono::steady_clock;
using namespace wwiv::common;
using namespace wwiv::local::io;
using namespace wwiv::strings;
using namespace wwiv::stl;


bool inli(std::string* outBuffer, std::string* rollover, std::string::size_type maxlen, bool add_crlf,
          bool allow_previous, bool two_color, bool clear_previous_line) {
  char buffer[4096] = {0}, rollover_buffer[4096] = {0};
  to_char_array(buffer, *outBuffer);
  if (rollover) {
    to_char_array(rollover_buffer, *rollover);
  } else {
    memset(rollover_buffer, 0, sizeof(rollover_buffer));
  }
  bool ret = inli(buffer, rollover_buffer, maxlen, add_crlf, allow_previous, two_color, clear_previous_line);
  outBuffer->assign(buffer);
  if (rollover) {
    rollover->assign(rollover_buffer);
  }
  return ret;
}

// returns true if needs to keep inputting this line
bool inli(char *buffer, char *rollover, std::string::size_type nMaxLen, bool add_crlf, bool allow_previous,
          bool two_color, bool clear_previous_line) {
  char rollover_buffer[255];

  CHECK_NOTNULL(buffer);
  CHECK_NOTNULL(rollover);
  if (buffer == nullptr || rollover == nullptr) {
    // Should never happen from previous CHECKs but makes the static
    // analysis happy in MSVC.
    return false;
  }

  const auto cm = a()->sess().chatting();

  const auto begx = bout.wherex();
  if (rollover[0] != 0) {
    char* ss = rollover_buffer;
    for (int i = 0; rollover[i]; i++) {
      if (rollover[i] == CC || rollover[i] == CO) {
        *ss++ = 'P' - '@';
      } else {
        *ss++ = rollover[i];
      }
      // Add a second ^P if we are working on RIP codes
      if (rollover[i] == CO && rollover[i + 1] != CO && rollover[i - 1] != CO) {
        *ss++ = 'P' - '@';
      }
    }
    *ss = '\0';
    if (bin.charbufferpointer_) {
      char szTempBuffer[255];
      strcpy(szTempBuffer, rollover_buffer);
      strcat(szTempBuffer, &bin.charbuffer[bin.charbufferpointer_]);
      strcpy(&bin.charbuffer[1], szTempBuffer);
      bin.charbufferpointer_ = 1;
    } else {
      strcpy(&bin.charbuffer[1], rollover_buffer);
      bin.charbufferpointer_ = 1;
    }
    rollover[0] = '\0';
  }
  std::string::size_type cp = 0;
  auto done = false;
  unsigned char ch;
  do {
    ch = bin.getkey();
    if (two_color) {
      bout.ansic(bin.IsLastKeyLocal() ? 1 : 0);
    }
    if (cm != chatting_t::none && a()->sess().chatting() == chatting_t::none) {
        ch = RETURN;
    }
    if (ch >= SPACE) {
      if (bout.wherex() < (a()->user()->screen_width() - 1) && cp < nMaxLen) {
        buffer[cp++] = ch;
        bout.outchr(ch);
        if (bout.wherex() == (a()->user()->screen_width() - 1)) {
          done = true;
        }
      } else {
        if (bout.wherex() >= (a()->user()->screen_width() - 1)) {
          done = true;
        }
      }
    } else switch (ch) {
      case CG:
        break;
      case RETURN:                            // C/R
        buffer[cp] = '\0';
        done = true;
        break;
      case BACKSPACE:                             // Backspace
        if (cp) {
          if (buffer[cp - 2] == CC) {
            cp -= 2;
            bout.ansic(0);
          } else {
            if (buffer[cp - 1] == BACKSPACE) {
              cp--;
              bout.outchr(SPACE);
            } else {
              cp--;
              bout.bs();
            }
          }
        } else if (allow_previous) {
          if (okansi()) {
            if (clear_previous_line) {
              bout.clear_whole_line();
            }
            bout.outstr("\x1b[1A");
          } else {
            bout.outstr("[*> Previous Line <*]\r\n");
          }
          return true;
        }
        break;
      case CX:                            // Ctrl-X
        while (bout.wherex() > begx) {
          bout.bs();
          cp = 0;
        }
        bout.ansic(0);
        break;
      case CW:                            // Ctrl-W
        if (cp) {
          do {
            if (buffer[cp - 2] == CC) {
              cp -= 2;
              bout.ansic(0);
            } else if (buffer[cp - 1] == BACKSPACE) {
              cp--;
              bout.outchr(SPACE);
            } else {
              cp--;
              bout.bs();
            }
          } while (cp && buffer[cp - 1] != SPACE && buffer[cp - 1] != BACKSPACE);
        }
        break;
      case CN:                            // Ctrl-N
        if (bout.wherex() && cp < nMaxLen) {
          bout.outchr(BACKSPACE);
          buffer[cp++] = BACKSPACE;
        }
        break;
      case CP:                            // Ctrl-P
        if (cp < nMaxLen - 1) {
          ch = bin.getkey();
          if (ch >= SPACE && ch <= 126) {
            buffer[cp++] = CC;
            buffer[cp++] = ch;
            bout.ansic(ch - '0');
          } else if (ch == CP && cp < nMaxLen - 2) {
            ch = bin.getkey();
            if (ch != CP) {
              buffer[cp++] = CO;
              buffer[cp++] = CO;
              buffer[cp++] = ch;
              bout.outchr('\xf');
              bout.outchr('\xf');
              bout.outchr(ch);
            }
          }
        }
        break;
      case TAB: {                           // Tab
        int charsNeeded = 5 - (cp % 5);
        if ((cp + charsNeeded) < nMaxLen
            && (bout.wherex() + charsNeeded) < a()->user()->screen_width()) {
          charsNeeded = 5 - ((bout.wherex() + 1) % 5);
          for (auto j = 0; j < charsNeeded; j++) {
            buffer[cp++] = SPACE;
            bout.outchr(SPACE);
          }
        }
      }
      break;
      }
  } while (!done && !a()->sess().hangup());

  if (a()->sess().hangup()) {
    // Caller isn't here, so we are not saving any message.
    return false;
  }

  if (ch != RETURN) {
    auto lastwordstart = cp - 1;
    while (lastwordstart > 0 && buffer[lastwordstart] != SPACE && buffer[lastwordstart] != BACKSPACE) {
      lastwordstart--;
    }
    if (lastwordstart > static_cast<std::string::size_type>(bout.wherex() / 2)
        && lastwordstart != (cp - 1)) {
      const auto lastwordlen = cp - lastwordstart - 1;
      for (std::string::size_type j = 0; j < lastwordlen; j++) {
        bout.outchr(BACKSPACE);
      }
      for (std::string::size_type j = 0; j < lastwordlen; j++) {
        bout.outchr(SPACE);
      }
      for (std::string::size_type j = 0; j < lastwordlen; j++) {
        rollover[j] = buffer[cp - lastwordlen + j];
      }
      rollover[lastwordlen] = '\0';
      cp -= lastwordlen;
    }
    buffer[cp++] = CA;
    buffer[cp] = '\0';
  }
  if (add_crlf) {
    bout.nl();
  }
  return false;
}


// Returns 1 if current user has sysop access (permanent or temporary), else
// returns 0.
bool so() {
  return a()->sess().effective_sl() == 255;
}

/**
 * Checks for Co-SysOp status
 * @return true if current user has limited co-sysop access (or better)
 */
bool cs() {
  if (so()) {
    return true;
  }

  return (a()->config()->sl(a()->sess().effective_sl()).ability & ability_cosysop) ? true : false;
}


/**
 * Checks for limited Co-SysOp status
 * <em>Note: Limited co sysop status may be for this message area only.</em>
 *
 * @return true if current user has limited co-sysop access (or better)
 */
bool lcs() { return lcs(a()->context(), a()->current_user_sub().subnum); }

bool lcs(Context& ctx, int subnum) {
  const auto sl = ctx.session_context().effective_sl();
  if (sl == 255) {
    return true;
  }
  const auto ability = ctx.config().sl(sl).ability;
  if (ability & ability_cosysop) {
    return true;
  }
  if (ability & ability_limited_cosysop) {
    // A limited co-sysop's sub is the first qscan entry; 999 means all subs.
    const auto* qsc = ctx.session_context().qsc;
    return qsc && (*qsc == 999 || (subnum >= 0 && *qsc == static_cast<uint32_t>(subnum)));
  }
  return false;
}

bool can_read_anonymous_posts(Context& ctx, int subnum) {
  return lcs(ctx, subnum) ||
         (ctx.config().sl(ctx.session_context().effective_sl()).ability & ability_read_post_anony);
}


// Returns 1 if sysop is "chatable", else returns 0. Takes into account
// current user's chat restriction (if any) and sysop high and low times,
// if any, as well as status of scroll-lock key.
bool sysop2() {
  if (!sysop1()) {
    return false;
  }
  if (a()->user()->restrict_chat()) {
    return false;
  }
  if (a()->config()->sysop_low_time() != a()->config()->sysop_high_time()) {
    const auto m = minutes_since_midnight();
    if (a()->config()->sysop_high_time() > a()->config()->sysop_low_time()) {
      if (m <= a()->config()->sysop_low_time() || m >= a()->config()->sysop_high_time()) {
        return false;
      }
    } else if (m <= a()->config()->sysop_low_time() && m >= a()->config()->sysop_high_time()) {
      return false;
    }
  }
  return true;
}

// Returns 1 if ANSI detected, or if local user, else returns 0. Uses the
// cursor position interrogation ANSI sequence for remote detection.
//
// DA1 (ESC [ c) is sent right before the cursor position query, so the same
// round trip also finds out whether the terminal can draw Sixel graphics.
// The result is kept in the session's terminal_caps().
int check_ansi() {
  a()->sess().terminal_caps(TerminalCaps{});
  if (!a()->sess().incom()) {
    return 1;
  }

  int screen_cols = 0;
  int screen_rows = 0;
  if (const auto o = bin.screen_size()) {
    const auto& ss = o.value();
    screen_cols = ss.x;
    screen_rows = ss.y;
    VLOG(1) << "Screen size: x: " << ss.x << "; y: " << ss.y;
  } else {
    LOG(WARNING) << "Unable to get screen size from terminal.";
  }

  auto* io = bin.remoteIO();
  if (!io->can_probe_terminal()) {
    return io->screen_position() ? 1 : 0;
  }

  const auto replies = ProbeTerminal(*io, kDA1Query);
  auto caps = ToTerminalCaps(replies);
  if (caps.sixel && replies.position) {
    // Only Sixel terminals are asked for their cell size, so everyone else
    // keeps a single round trip.
    // CSI 16 t, plus the text area pixel size queries (CSI 14 t and
    // CSI ? 2 ; 1 S) for terminals such as SyncTERM that ignore CSI 16 t.
    const auto cell = ProbeTerminal(*io, kCellSizeQueries);
    caps.cell_width_px = cell.cell_width_px;
    caps.cell_height_px = cell.cell_height_px;
    const auto area = TextAreaPixelsFromReplies(cell, caps.cterm_version);
    int area_w = area.width;
    int area_h = area.height;
    if (caps.cterm_version > 0 && area_w > 0 && area_h > 0 && screen_cols > 0 &&
        screen_rows > 0 && (area_w % screen_cols != 0 || area_h % screen_rows != 0)) {
      // SyncTERM fonts are whole pixels, so a text area that doesn't divide
      // evenly by the grid means the grid doesn't match the font, for example
      // 640x400 (80x25, 8x16) divided by 24 rows, which would give 8x17 and a
      // 400 px tall 24-row card. Ignore it and use SyncTERM's 8x16 cell.
      area_w = 0;
      area_h = 0;
    }
    if (caps.cell_width_px <= 0 || caps.cell_height_px <= 0) {
      const auto derived = CellSizeFromTextArea(area_w, area_h, screen_cols, screen_rows);
      caps.cell_width_px = derived.width;
      caps.cell_height_px = derived.height;
    }
    caps.text_area_width_px = area_w;
    caps.text_area_height_px = area_h;
    caps.screen_cols = screen_cols;
    caps.screen_rows = screen_rows;
  }
  a()->sess().terminal_caps(caps);
  VLOG(1) << "Terminal: DA1: " << (replies.da1 ? "yes" : "no")
          << "; CTerm: " << replies.cterm_version << "; Sixel: " << (caps.sixel ? "yes" : "no")
          << "; cell: " << caps.cell_width_px << "x" << caps.cell_height_px;
  return replies.position ? 1 : 0;
}

std::string YesNoString(bool bYesNo) {
  return bYesNo ? "Yes" : "No";
}
