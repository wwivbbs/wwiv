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
#include "common/terminal_caps.h"

#include <cstdint>

#include "core/log.h"
#include "core/os.h"
#include <algorithm>
#include <chrono>
#include <iterator>
#include <string>

namespace wwiv::common {

using namespace std::chrono;
using namespace std::chrono_literals;

namespace {

// "CTerm" in ASCII, which starts SyncTERM's reply to DA1.
constexpr int kCTermId[] = {67, 84, 101, 114, 109};

// Upper bound on the bytes collected while probing, so a terminal (or a
// caller) sending junk can't grow the buffer without limit.
constexpr std::string::size_type kMaxProbeReplySize = 512;

// One CSI sequence: ESC [ [prefix] params final.
struct Csi {
  char prefix{0};
  std::vector<int> params;
  char final_byte{0};
};

// Parses the CSI sequence starting just after "ESC [" at pos. On success
// advances pos past the final byte.
std::optional<Csi> ParseCsi(std::string_view data, std::string_view::size_type& pos) {
  Csi csi;
  auto i = pos;
  if (i < data.size() && (data[i] == '?' || data[i] == '=' || data[i] == '>')) {
    csi.prefix = data[i++];
  }
  int current = 0;
  bool have_digit = false;
  for (; i < data.size(); ++i) {
    const auto ch = data[i];
    if (ch >= '0' && ch <= '9') {
      // Clamp so a long run of digits can't overflow.
      if (current < 100000) {
        current = current * 10 + (ch - '0');
      }
      have_digit = true;
    } else if (ch == ';') {
      csi.params.push_back(current);
      current = 0;
      have_digit = false;
    } else if (ch >= 0x40 && ch <= 0x7e) {
      if (have_digit || !csi.params.empty()) {
        csi.params.push_back(current);
      }
      csi.final_byte = ch;
      pos = i + 1;
      return csi;
    } else {
      // Not a reply we understand (or it was cut off).
      return std::nullopt;
    }
  }
  return std::nullopt;
}

bool IsCTermReply(const Csi& csi) {
  if (csi.prefix != '=' || csi.final_byte != 'c' || csi.params.size() < 6) {
    return false;
  }
  for (std::size_t i = 0; i < std::size(kCTermId); i++) {
    if (csi.params[i] != kCTermId[i]) {
      return false;
    }
  }
  return true;
}

// True if the DCS starting at start (ESC P) is a Sixel introducer: optional
// parameter bytes (digits and ';') followed by 'q'.
bool IsSixelIntroducer(std::string_view data, std::string_view::size_type start) {
  auto i = start + 2;
  while (i < data.size() && ((data[i] >= '0' && data[i] <= '9') || data[i] == ';')) {
    ++i;
  }
  return i < data.size() && data[i] == 'q';
}

} // namespace

TerminalReplies ParseTerminalReplies(std::string_view data) {
  TerminalReplies r;
  std::string_view::size_type pos = 0;
  while (pos < data.size()) {
    const auto esc = data.find('\x1b', pos);
    if (esc == std::string_view::npos || esc + 1 >= data.size()) {
      break;
    }
    pos = esc + 1;
    if (data[pos] != '[') {
      continue;
    }
    ++pos;
    const auto o = ParseCsi(data, pos);
    if (!o) {
      continue;
    }
    const auto& csi = o.value();
    if (csi.prefix == '?' && csi.final_byte == 'c') {
      r.da1 = true;
      r.da1_attributes = csi.params;
    } else if (IsCTermReply(csi)) {
      const auto major = csi.params[5];
      const auto minor = csi.params.size() > 6 ? csi.params[6] : 0;
      r.cterm_version = major * 1000 + minor;
    } else if (csi.prefix == 0 && csi.final_byte == 'R' && csi.params.size() == 2) {
      r.position = ScreenPos{csi.params[1], csi.params[0]};
    } else if (csi.prefix == 0 && csi.final_byte == 't' && csi.params.size() == 3 &&
               csi.params[0] == 6) {
      r.cell_height_px = csi.params[1];
      r.cell_width_px = csi.params[2];
    } else if (csi.prefix == 0 && csi.final_byte == 't' && csi.params.size() == 3 &&
               csi.params[0] == 4) {
      r.text_area_height_px = csi.params[1];
      r.text_area_width_px = csi.params[2];
    } else if (csi.prefix == '?' && csi.final_byte == 'S' && csi.params.size() == 4 &&
               csi.params[0] == 2 && csi.params[1] == 0) {
      // The second parameter is the status: 0 means success.
      // Kept apart from the CSI 14 t reply: on standard xterm this is the
      // maximum Sixel image size (often 1000x1000), not the text area.
      r.sixel_geometry_width_px = csi.params[2];
      r.sixel_geometry_height_px = csi.params[3];
    }
  }
  return r;
}

TerminalCaps ToTerminalCaps(const TerminalReplies& replies) {
  TerminalCaps caps;
  if (replies.da1) {
    // The first parameter is the device class (62 = VT220, and so on), not an
    // attribute, so only look at the ones after it.
    for (std::size_t i = 1; i < replies.da1_attributes.size(); i++) {
      if (replies.da1_attributes[i] == kDA1SixelAttribute) {
        caps.sixel = true;
      }
    }
  }
  if (replies.cterm_version >= kCTermFirstSixelVersion) {
    caps.sixel = true;
  }
  caps.cell_width_px = replies.cell_width_px;
  caps.cell_height_px = replies.cell_height_px;
  caps.cterm_version = replies.cterm_version;
  return caps;
}

CellSize CellSizeFromTextArea(int text_area_width_px, int text_area_height_px, int cols,
                             int rows) {
  if (text_area_width_px <= 0 || text_area_height_px <= 0 || cols <= 0 || rows <= 0) {
    return {};
  }
  // Replies are remote input. Reject sizes no real text area or grid has, so
  // the rounding below can't overflow and a bogus reply can't look plausible.
  constexpr int kMaxTextAreaPx = 16384;
  constexpr int kMaxGridCells = 1000;
  if (text_area_width_px > kMaxTextAreaPx || text_area_height_px > kMaxTextAreaPx ||
      cols > kMaxGridCells || rows > kMaxGridCells) {
    return {};
  }
  // Round to the nearest pixel. Fractional cells (for example 9.6 px wide in a
  // browser) are kept exactly by sizing the Sixel canvas from the text area
  // pixel size instead; this integer value is only the fallback cell size.
  const auto round_div = [](int px, int cells) {
    return static_cast<int>((static_cast<int64_t>(px) + cells / 2) / cells);
  };
  return CellSize{round_div(text_area_width_px, cols), round_div(text_area_height_px, rows)};
}

bool CTermTextAreaMismatch(int cterm_version, int text_area_width_px, int text_area_height_px,
                           int cols, int rows) noexcept {
  if (cterm_version <= 0 || text_area_width_px <= 0 || text_area_height_px <= 0 || cols <= 0 ||
      rows <= 0) {
    return false;
  }
  // SyncTERM fonts are whole pixels. A width that doesn't divide evenly by the
  // columns means fractional cells (xterm.js), and a height that divides evenly
  // by the rows fits the detected grid.
  if (text_area_width_px % cols != 0 || text_area_height_px % rows == 0) {
    return false;
  }
  const int cell_w = text_area_width_px / cols;

  // SyncTERM's built-in fonts: 8x8, 8x14, 8x16, 9x16, and 12x20.
  const auto builtin_font = [cell_w](int cell_h) {
    return (cell_w == 8 && (cell_h == 8 || cell_h == 14 || cell_h == 16)) ||
           (cell_w == 9 && cell_h == 16) || (cell_w == 12 && cell_h == 20);
  };

  // The status line usually accounts for a difference of one row. Accept a
  // custom font there too, but only at a width SyncTERM fonts use, so a
  // browser with whole-pixel columns and fractional rows isn't caught.
  const bool syncterm_width = cell_w == 8 || cell_w == 9 || cell_w == 12;
  const int64_t above = static_cast<int64_t>(rows) + 1;
  for (const int64_t other : {static_cast<int64_t>(rows) - 1, above}) {
    if (other > 0 && text_area_height_px % other == 0) {
      const int64_t cell_h = text_area_height_px / other;
      if (syncterm_width && cell_h >= 6 && cell_h <= 64) {
        return true;
      }
    }
  }

  // Other screen modes of SyncTERM.
  for (const int other : {14, 21, 24, 25, 28, 30, 34, 37, 43, 50, 52, 60}) {
    if (other != rows && text_area_height_px % other == 0 &&
        builtin_font(text_area_height_px / other)) {
      return true;
    }
  }
  return false;
}

CellSize TextAreaPixelsFromReplies(const TerminalReplies& replies, int cterm_version) {
  if (replies.text_area_width_px > 0 && replies.text_area_height_px > 0) {
    return CellSize{replies.text_area_width_px, replies.text_area_height_px};
  }
  // Only SyncTERM reports its text area through CSI ? 2 ; 1 S. Standard xterm
  // answers that query with its maximum Sixel image size instead.
  if (cterm_version > 0 && replies.sixel_geometry_width_px > 0 &&
      replies.sixel_geometry_height_px > 0) {
    return CellSize{replies.sixel_geometry_width_px, replies.sixel_geometry_height_px};
  }
  return {};
}

TerminalReplies ProbeTerminal(RemoteIO& io, std::string_view query) {
  // Clear inbound
  io.purgeIn();

  std::string request{query};
  request.append("\x1b[6n");
  io.write(request.c_str(), static_cast<unsigned int>(request.size()));

  // Wait up to 3 seconds for the reply to start, and then up to 1 second
  // after each byte, as screen_position() does. However long the bytes keep
  // coming, never wait more than 3 seconds in all, so a caller can't hold
  // the node by sending a byte just before each 1 second timeout.
  const auto overall_deadline = steady_clock::now() + 3s;
  auto deadline = overall_deadline;
  std::string reply;
  while (steady_clock::now() < deadline && io.connected()) {
    const auto ch = io.getW();
    if (!ch) {
      os::sleep_for(1ms);
      continue;
    }
    deadline = std::min(overall_deadline, steady_clock::now() + 1s);
    reply.push_back(static_cast<char>(ch));
    if (ch == 'R') {
      // Stop once the DSR reply is in.
      if (auto r = ParseTerminalReplies(reply); r.position) {
        VLOG(1) << "ProbeTerminal: replies: " << reply.size() << " bytes.";
        return r;
      }
    }
    if (reply.size() > kMaxProbeReplySize) {
      break;
    }
  }
  return ParseTerminalReplies(reply);
}

std::string_view FindSixelData(std::string_view data) {
  // Use the first DCS that is a Sixel introducer and has its ST (ESC \).
  for (auto start = data.find("\x1bP"); start != std::string_view::npos;
       start = data.find("\x1bP", start + 2)) {
    if (!IsSixelIntroducer(data, start)) {
      continue;
    }
    const auto end = data.find("\x1b\\", start + 2);
    if (end == std::string_view::npos) {
      // No ST after this one, so none after any later one either.
      return {};
    }
    const auto next = data.find("\x1bP", start + 2);
    if (next != std::string_view::npos && next < end) {
      // This Sixel data was never ended; don't span into the next DCS.
      continue;
    }
    return data.substr(start, end + 2 - start);
  }
  return {};
}

std::optional<SixelSize> SixelRasterSize(std::string_view sixel) {
  // Skip the DCS parameters and the 'q' that starts the Sixel data.
  const auto q = sixel.find('q');
  if (q == std::string_view::npos || q + 1 >= sixel.size() || sixel[q + 1] != '"') {
    return std::nullopt;
  }
  std::vector<int> params;
  int current = 0;
  for (auto i = q + 2; i < sixel.size(); ++i) {
    const auto ch = sixel[i];
    if (ch >= '0' && ch <= '9') {
      if (current < 100000) {
        current = current * 10 + (ch - '0');
      }
    } else if (ch == ';') {
      params.push_back(current);
      current = 0;
    } else {
      params.push_back(current);
      break;
    }
  }
  if (params.size() < 4) {
    return std::nullopt;
  }
  return SixelSize{params[2], params[3]};
}

} // namespace wwiv::common
