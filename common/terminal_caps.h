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
#ifndef INCLUDED_COMMON_TERMINAL_CAPS_H
#define INCLUDED_COMMON_TERMINAL_CAPS_H

#include "common/remote_io.h"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wwiv::common {

/** DA1 (Primary Device Attributes) query: ESC [ c */
inline constexpr char kDA1Query[] = "\x1b[c";
/** Asks for the character cell size in pixels: CSI 16 t (reply CSI 6 ; h ; w t) */
inline constexpr char kCellSizeQuery[] = "\x1b[16t";
/**
 * Asks for the pixel size of the text area: CSI 14 t (reply CSI 4 ; h ; w t).
 * Divided by the text area's rows and columns, this gives the cell size on
 * terminals that answer CSI 14 t but not CSI 16 t.
 */
inline constexpr char kTextAreaPixelSizeQuery[] = "\x1b[14t";
/**
 * xterm Sixel graphics geometry query, CSI ? 2 ; 1 S. SyncTERM (1.9 and later)
 * answers CSI ? 2 ; 0 ; width ; height S with the pixel size of its text area.
 * SyncTERM's CSI t is its own palette command, so it ignores CSI 16 t and
 * CSI 14 t.
 */
inline constexpr char kSixelGeometryQuery[] = "\x1b[?2;1S";
/**
 * Everything sent to a Sixel terminal to learn its cell size, in one round
 * trip (followed by DSR). Terminals answer only the queries they know.
 */
inline constexpr char kCellSizeQueries[] = "\x1b[16t\x1b[14t\x1b[?2;1S";

/** DA1 attribute that means the terminal can draw Sixel graphics. */
inline constexpr int kDA1SixelAttribute = 4;
/**
 * First CTerm (SyncTERM) version that draws Sixel, as major * 1000 + minor.
 * This matches what Synchronet checks for.
 */
inline constexpr int kCTermFirstSixelVersion = 1189;

/**
 * What the caller's terminal can do beyond ANSI. This belongs to the
 * connection, not the user, since the same user may call from different
 * terminals.
 */
struct TerminalCaps {
  // True if the terminal can draw Sixel graphics.
  bool sixel{false};
  // Size of one character cell in pixels, or 0 if unknown.
  int cell_width_px{0};
  int cell_height_px{0};
  // CTerm version (major * 1000 + minor) if the terminal is SyncTERM, else 0.
  int cterm_version{0};
  // Pixel size of the text area, from CSI 14 t or CSI ? 2 ; 1 S, or 0.
  // Unlike the rounded CSI 16 t cell size, dividing this by the text grid
  // keeps fractional cell sizes (xterm.js cells are often fractional).
  int text_area_width_px{0};
  int text_area_height_px{0};
  // Text grid the pixel size above belongs to, or 0 if unknown.
  int screen_cols{0};
  int screen_rows{0};
};

/** Everything understood from the replies to the logon terminal probe. */
struct TerminalReplies {
  // Cursor position from the DSR (ESC [ row ; col R) reply.
  std::optional<ScreenPos> position;
  // True if a standard DA1 reply (ESC [ ? Ps ; ... c) was seen.
  bool da1{false};
  // The DA1 parameters, including the leading device class.
  std::vector<int> da1_attributes;
  // CTerm version (major * 1000 + minor) from SyncTERM's
  // ESC [ = 67;84;101;114;109;major;minor c reply, or 0.
  int cterm_version{0};
  // From the CSI 6 ; h ; w t reply, or 0.
  int cell_width_px{0};
  int cell_height_px{0};
  // Pixel size of the text area, from the CSI 4 ; h ; w t reply to CSI 14 t, or 0.
  int text_area_width_px{0};
  int text_area_height_px{0};
  // From the CSI ? 2 ; 0 ; w ; h S reply to CSI ? 2 ; 1 S, or 0.
  // SyncTERM reports its text area this way. Standard xterm reports its
  // maximum Sixel image size (often 1000x1000) instead.
  int sixel_geometry_width_px{0};
  int sixel_geometry_height_px{0};
};

/** A character cell size in pixels. */
struct CellSize {
  int width{0};
  int height{0};
};

/**
 * Works out the cell size from the pixel size of the text area and the text
 * area's size in character cells, rounded to the nearest pixel. Returns 0x0
 * if either is unknown.
 */
[[nodiscard]] CellSize CellSizeFromTextArea(int text_area_width_px, int text_area_height_px,
                                            int cols, int rows);

/**
 * True when a CTerm text area is made of whole-pixel cells for a different
 * number of rows than the detected grid, for example SyncTERM's 640x400
 * (80x25 at 8x16) with a 24-row grid. Such an area should be ignored.
 * A fractional area, as reported by a browser such as xterm.js that answers
 * as CTerm, is not a mismatch and is used as reported.
 */
[[nodiscard]] bool CTermTextAreaMismatch(int cterm_version, int text_area_width_px,
                                         int text_area_height_px, int cols, int rows) noexcept;

/**
 * Picks the text area's pixel size from the replies. The CSI 14 t reply wins.
 * The CSI ? 2 ; 1 S reply is used only when CSI 14 t was not answered and the
 * terminal is SyncTERM (cterm_version > 0), because standard xterm answers
 * CSI ? 2 ; 1 S with its maximum Sixel image size. Returns 0x0 if unknown.
 * The returned CellSize holds the text area width and height, not a cell.
 */
[[nodiscard]] CellSize TextAreaPixelsFromReplies(const TerminalReplies& replies,
                                                 int cterm_version);

/**
 * Parses the bytes a terminal sent back after being sent DA1, CSI 16 t,
 * CSI 14 t, CSI ? 2 ; 1 S and/or DSR. Unknown sequences and stray bytes are
 * ignored.
 */
[[nodiscard]] TerminalReplies ParseTerminalReplies(std::string_view data);

/** Works out the terminal capabilities from its replies. */
[[nodiscard]] TerminalCaps ToTerminalCaps(const TerminalReplies& replies);

/**
 * Sends query followed by DSR (ESC [ 6 n) and collects the replies until the
 * DSR reply arrives or the wait times out. Terminals answer in order, so
 * once the DSR reply is in, any reply to query has arrived too, and terminals
 * that ignore query cost no extra wait.
 */
[[nodiscard]] TerminalReplies ProbeTerminal(RemoteIO& io, std::string_view query);

/**
 * Returns the Sixel image in data: from the first Sixel DCS (ESC P, optional
 * parameters, then 'q') through the matching ST (ESC \), or an empty view if
 * there isn't a complete one. Other DCS sequences are skipped.
 * Anything outside of it, such as a SAUCE record, is dropped.
 */
[[nodiscard]] std::string_view FindSixelData(std::string_view data);

struct SixelSize {
  int width{0};
  int height{0};
};

/**
 * Returns the size from the raster attributes (" Pan ; Pad ; Ph ; Pv) at
 * the start of the Sixel data, if there are any.
 */
[[nodiscard]] std::optional<SixelSize> SixelRasterSize(std::string_view sixel);

} // namespace wwiv::common

#endif
