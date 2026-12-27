/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*              Copyright (C)2014-2022, WWIV Software Services            */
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
#ifndef INCLUDED_COMMON_PRINTFILE_H
#define INCLUDED_COMMON_PRINTFILE_H

#include "common/output.h"
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace wwiv::sdk {
class Config;
}

namespace wwiv::common {

/** Returns a random number in [0, max_inclusive], like os::random_number. */
using random_number_fn = std::function<int(int max_inclusive)>;

/** What the caller can display; used to pick a display file. */
struct display_file_request_t {
  bool ansi{false};
  bool color{false};
  /** True if the caller's terminal can draw Sixel images. */
  bool sixel{false};
  int cols{80};
  int lines{25};
  /**
   * True until the BBS has been upgraded to sdk::kConfigRevisionDisplayFileVariants: a
   * bare number in a file name is then a minimum width, not a random version.
   */
  bool bare_number_is_width{false};
};

/** The parts of a display file name: <base>[.<n>][.c<cols>[x<lines>]].<ext> */
struct display_file_name_t {
  /** Random version; 0 when the name has no .<n> */
  int version{0};
  /** Minimum width; 0 when the name has no size. */
  int cols{0};
  /** Minimum height; 0 when the name has no height. */
  int lines{0};
  /** Extension without the dot, lower case: ans, b&w or msg. */
  std::string ext;
  /** True when cols came from an old-style bare number (<base>.<N>.<ext>). */
  bool bare_width{false};
};

/**
 * Parses filename as a display file name for base. Returns nothing if it is not one, or
 * if its extension is not six, ans, b&w or msg.
 */
std::optional<display_file_name_t> ParseDisplayFileName(const std::string& base,
                                                        const std::string& filename,
                                                        bool bare_number_is_width);

/**
 * Finds the display file to show for basename, searching dirs in order. In the first
 * directory holding a file of a type the caller can display, it picks the type (six, for
 * Sixel callers with ANSI and color, then ans,
 * then b&w, then msg), then the size class that fits the screen with the largest width
 * and then height (or the smallest size class if none fit), then picks one version of
 * that size class using random.
 *
 * If basename contains a '.', it already names a file with an extension, and the first
 * directory holding it wins, with no variant lookup.
 *
 * Returns basename if nothing matches.
 */
std::filesystem::path ResolveDisplayFile(const std::vector<std::filesystem::path>& dirs,
                                         const std::string& basename,
                                         const display_file_request_t& request,
                                         const random_number_fn& random);

/**
 * Creates the fully qualified filename to display to user, adding the directory,
 * extension, and size and random variants as needed. config says how to read a bare
 * number in a file name. See ResolveDisplayFile.
 *
 * When sixel is true (the caller's terminal can draw Sixel images) and the user has ANSI
 * and color, a .six file is tried before the .ans one.
 */
std::filesystem::path CreateFullPathToPrint(const std::vector<std::filesystem::path>& dirs,
                                            const sdk::User& user, const sdk::Config& config,
                                            const std::string& basename, bool sixel = false);

} // namespace wwiv::common

#endif
