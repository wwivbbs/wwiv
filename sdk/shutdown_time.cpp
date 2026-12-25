/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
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
/**************************************************************************/
#include "sdk/shutdown_time.h"

#include "core/file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/config.h"
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>

namespace wwiv::sdk {

using namespace wwiv::core;
using namespace wwiv::strings;
using std::chrono::system_clock;

bool WriteShutdownTime(const Config& config, int node, system_clock::time_point when) {
  const auto dir = config.scratch_dir(node);
  const auto temp = FilePath(dir, "shutdown.new");
  const auto time = system_clock::to_time_t(std::chrono::ceil<std::chrono::seconds>(when));
  {
    TextFile f(temp, "wt");
    if (!f || f.WriteLine(std::to_string(time)) <= 0) {
      return false;
    }
  }
  // So the BBS never sees half of it.
  std::error_code ec;
  std::filesystem::rename(temp, FilePath(dir, SHUTDOWN_WWIV), ec);
  return !ec;
}

void RemoveShutdownTime(const Config& config, int node) {
  std::error_code ec;
  std::filesystem::remove(FilePath(config.scratch_dir(node), SHUTDOWN_WWIV), ec);
}

std::optional<system_clock::time_point> TakeShutdownTime(const std::filesystem::path& scratch_dir) {
  const auto path = FilePath(scratch_dir, SHUTDOWN_WWIV);
  if (!File::Exists(path)) {
    return std::nullopt;
  }
  std::string text;
  if (TextFile f(path, "rt"); f) {
    text = f.ReadFileIntoString();
  }
  if (!File::Remove(path)) {
    LOG(WARNING) << "Unable to remove: " << path;
  }
  const auto t = to_number<int64_t>(StringTrim(text));
  if (t <= 0) {
    LOG(WARNING) << "No time in " << path << ": '" << text << "'";
    return std::nullopt;
  }
  return system_clock::from_time_t(static_cast<time_t>(t));
}

} // namespace wwiv::sdk
