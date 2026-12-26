/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services              */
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
#include "bbs/received_files.h"

#include "core/file.h"
#include "core/findfiles.h"
#include "core/log.h"
#include "core/strings.h"
#include <algorithm>
#include <string>
#include <system_error>
#include <vector>

namespace wwiv::bbs {

using wwiv::strings::iequals;
using wwiv::strings::ToStringLowerCase;

int lowercase_received_files(const std::filesystem::path& dir) {
#ifdef _WIN32
  (void)dir;
  return 0;
#else
  std::error_code ec;
  std::vector<std::filesystem::path> to_rename;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    if (!e.is_regular_file(ec)) {
      continue;
    }
    const auto name = e.path().filename().string();
    if (name != ToStringLowerCase(name)) {
      to_rename.push_back(e.path());
    }
  }
  auto renamed = 0;
  for (const auto& from : to_rename) {
    const auto to = from.parent_path() / ToStringLowerCase(from.filename().string());
    if (std::filesystem::exists(to, ec)) {
      LOG(WARNING) << "Not renaming received file " << from << ": " << to << " exists";
      continue;
    }
    std::filesystem::rename(from, to, ec);
    if (ec) {
      LOG(WARNING) << "Unable to rename received file " << from << ": " << ec.message();
      continue;
    }
    ++renamed;
  }
  return renamed;
#endif
}

bool find_received_file(const std::filesystem::path& path) {
  std::error_code ec;
  if (std::filesystem::exists(path, ec)) {
    return true;
  }
  // FindFile matches case-insensitively and returns the name as it is on disk.
  const auto found = wwiv::core::FindFile(path);
  if (!found) {
    return false;
  }
  std::filesystem::rename(*found, path, ec);
  if (ec) {
    LOG(WARNING) << "Unable to rename received file " << *found << ": " << ec.message();
    return false;
  }
  return true;
}

bool move_received_file(const std::vector<std::filesystem::path>& received,
                        const std::filesystem::path& path) {
  auto it = std::ranges::find_if(received, [&](const auto& p) {
    return iequals(p.filename().string(), path.filename().string());
  });
  if (it == received.end()) {
    if (received.size() != 1) {
      LOG(WARNING) << "Received " << received.size() << " files, but not " << path.filename();
      return false;
    }
    it = received.begin();
  }
  LOG(INFO) << "Move received file " << *it << " to " << path;
  if (!wwiv::core::File::Move(*it, path)) {
    LOG(ERROR) << "Unable to move received file " << *it << " to " << path;
    return false;
  }
  return true;
}

} // namespace wwiv::bbs
