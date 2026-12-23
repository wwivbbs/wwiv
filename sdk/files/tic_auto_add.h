/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2026, WWIV Software Services                  */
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
#ifndef INCLUDED_SDK_FILES_TIC_AUTO_ADD_H
#define INCLUDED_SDK_FILES_TIC_AUTO_ADD_H

#include "sdk/files/dirs.h"
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace wwiv::sdk {
class Config;
}
namespace wwiv::sdk::net {
class Network;
}

namespace wwiv::sdk::files {

class Tic;

// Settings for automatically creating file areas for unknown TIC AREA_TAGs.
struct tic_auto_add_settings_t {
  // True only when the network has auto_add enabled and its auto_add_ini file
  // has a [tic] section with "auto_add = true".
  bool enabled{false};
  // Base directory; each new file area gets a subdirectory named after its tag.
  std::filesystem::path base_path;
  std::string acs{"user.sl >= 10"};
  uint16_t maxfiles{500};
  // Directory conference keys, for example "A" or "AF". Empty means no
  // conferences.
  std::string conf;
  // Maximum number of file areas (config max_dirs). 0 means no limit.
  int max_dirs{0};
  // Friendly area descriptions from FILEBONE.NA, keyed by lowercase AREA_TAG.
  std::map<std::string, std::string> area_descriptions;
  // How long to wait for the shared dirs.lck semaphore in datadir.
  std::chrono::duration<double> lock_timeout{std::chrono::seconds(15)};
};

// Reads the [tic] section of the network's auto_add_ini file (the same file
// network2 uses to auto-add subs). All keys, including conf, are read from
// [tic] only; conf keys are validated against the directory conferences in
// conference.json, falling back to the first directory conference when none
// are valid or configured.
tic_auto_add_settings_t LoadTicAutoAddSettings(const Config& config, const net::Network& net);

// True if tag is safe to use as an AREA_TAG and as a directory name: 1 to 60
// characters of letters, digits, '.', '_', '-', '+', '#', '@', '!', '$', '%',
// '&', or '~', not starting or ending with '.', and not a reserved Windows
// device name.
bool IsSafeTicAreaTag(const std::string& tag);

// The .dir base filename for an AREA_TAG: the tag in lowercase, without '.',
// cut to 8 characters.
std::string TicAreaTagToDirFilename(const std::string& tag);

// Parses FILEBONE.NA lines into a map of lowercase AREA_TAG to description.
// Accepts "Area <TAG> <level> <flags> <Description>" lines, skips blank lines,
// '%', '#', and ';' comments, and "Group" lines, and accepts plain
// "<TAG> <Description>" lines as a fallback.
std::map<std::string, std::string> ParseFileboneNa(const std::vector<std::string>& lines);

// Finds or creates a file area for tic.area under a shared lock in datadir,
// reloading dirs.json from disk first so concurrent networkt runs do not
// clobber each other. If a directory whose filename matches the unaltered
// AREA_TAG already exists, ensures its path exists, attaches the AREA_TAG
// (keeping its name and path), saves dirs.json, and returns it. Otherwise
// creates a new directory with a unique 8-character filename, creates its
// folder under base_path, appends it to dirs, and saves dirs.json. Returns
// nullopt if auto-add is disabled, the tag is unsafe, dirs.json cannot be
// loaded, the lock cannot be acquired, a limit is reached, or anything fails
// (dirs is left unchanged).
std::optional<directory_t> AutoAddFileAreaForTic(Dirs& dirs, const Tic& tic,
                                                 const net::Network& net,
                                                 const std::filesystem::path& datadir,
                                                 const tic_auto_add_settings_t& settings);

} // namespace wwiv::sdk::files

#endif
