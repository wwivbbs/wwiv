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
};

/**
 * Parses the bytes a terminal sent back after being sent DA1, CSI 16 t and/or
 * DSR. Unknown sequences and stray bytes are ignored.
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
