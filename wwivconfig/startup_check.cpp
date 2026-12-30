/**************************************************************************/
/*                                                                        */
/*                  WWIV Initialization Utility Version 5                 */
/*               Copyright (C)2014-2022, WWIV Software Services           */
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

#include "wwivconfig/startup_check.h"

#include "core/os.h"
#include "core/wwiv_windows.h"
#include "sdk/filenames.h"

#include <array>
#include <exception>
#include <fstream>
#include <string_view>
#include <system_error>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace wwiv::wwivconfig {

namespace {

namespace fs = std::filesystem;

// Resolve the directory, but keep the original spelling if that is not possible.
fs::path physical_dir(const fs::path& p) {
  std::error_code ec;
  auto result = fs::canonical(p, ec);
  if (!ec) {
    return result;
  }
  result = p.lexically_normal();
  // lexically_normal() changes a trailing separator into a final ".".
  if (result != result.root_path() && (result.filename().empty() || result.filename() == ".") &&
      !result.parent_path().empty()) {
    result = result.parent_path();
  }
  return result;
}

fs::path physical_dir(const fs::path& cwd, const fs::path& dir) {
  return physical_dir(dir.is_absolute() ? dir : cwd / dir);
}

// Recognize WWIV's cereal JSON from a bounded prefix. Other programs also use
// the generic filename config.json.
bool looks_like_wwiv_config(const fs::path& p) {
  try {
    std::error_code ec;
    // Do not open directories, pipes, or other special files.
    if (!fs::is_regular_file(p, ec) || ec) {
      return false;
    }
    std::ifstream in(p, std::ios::binary);
    if (!in) {
      return false;
    }
    std::array<char, 4096> buffer{};
    in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto count = in.gcount();
    if (count <= 0) {
      return false;
    }
    const std::string_view s(buffer.data(), static_cast<size_t>(count));
    auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    size_t i = s.substr(0, 3) == "\xEF\xBB\xBF" ? 3 : 0;
    while (i < s.size() && space(s[i])) {
      ++i;
    }
    if (i >= s.size() || s[i] != '{') {
      return false;
    }

    int depth = 0;
    bool inside_config = false;
    for (; i < s.size(); ++i) {
      const char c = s[i];
      if (c == '{' || c == '[') {
        ++depth;
      } else if (c == '}' || c == ']') {
        --depth;
        if (depth < 2) {
          inside_config = false;
        }
      } else if (c == '"') {
        const size_t start = ++i;
        while (i < s.size() && s[i] != '"') {
          if (s[i] == '\\' && i + 1 < s.size()) {
            ++i;
          }
          ++i;
        }
        if (i >= s.size()) {
          break;
        }
        const auto key = s.substr(start, i - start);
        size_t next = i + 1;
        while (next < s.size() && space(s[next])) {
          ++next;
        }
        if (next >= s.size() || s[next] != ':') {
          continue;
        }
        ++next;
        while (next < s.size() && space(s[next])) {
          ++next;
        }
        if (depth == 1 && key == "config" && next < s.size() && s[next] == '{') {
          inside_config = true;
        } else if (inside_config && depth == 2 &&
                   (key == "header" || key == "systemname" || key == "sysopname" ||
                    key == "datadir")) {
          return true;
        }
      }
    }
  } catch (const std::exception&) {
    // An unreadable file can still be identified by its neighboring BBS data.
  }
  return false;
}

class Probe {
public:
  // Count broken symlinks as present: they are still signs of a configuration.
  bool present(const fs::path& p) {
    std::error_code ec;
    const auto status = fs::symlink_status(p, ec);
    if (!ec) {
      return status.type() != fs::file_type::not_found;
    }
    if (ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory &&
        error.empty()) {
      error = "Unable to check " + p.string() + ": " + ec.message();
    }
    return false;
  }

  fs::path config(const fs::path& dir) {
    for (const auto* name : {CONFIG_JSON, CONFIG_DAT}) {
      if (present(dir / name)) {
        return dir / name;
      }
    }
    return {};
  }

  // Look only for files created for a running board. A freshly unpacked
  // installer may already contain other files, including some in data/.
  fs::path data(const fs::path& dir, bool only_data_dir = false) {
    static constexpr std::array<const char*, 13> names = {
        STATUS_DAT, USER_LST, USER_QSC, NAMES_LST,    SUBS_JSON,  SUBS_DAT, SUBS_CNF,
        DIRS_JSON,  DIRS_DAT, DIRS_CNF, "wwivd.json", CONFIG_OVR, SUBS_XTR};
    const std::vector<fs::path> bases = only_data_dir ? std::vector<fs::path>{dir / "data"}
                                                      : std::vector<fs::path>{dir / "data", dir};
    for (const auto& base : bases) {
      for (const auto* name : names) {
        if (present(base / name)) {
          return base / name;
        }
      }
    }
    return {};
  }

  // A parent or executable directory may contain another program's config.json.
  // The selected board itself keeps the stricter config() check above.
  fs::path nearby_config(const fs::path& dir) {
    const auto json = dir / CONFIG_JSON;
    if (present(json)) {
      if (looks_like_wwiv_config(json)) {
        return json;
      }
      Probe sibling;
      if (!sibling.data(dir, true).empty()) {
        return json;
      }
    }
    // Legacy config.dat always identifies a WWIV board.
    if (present(dir / CONFIG_DAT)) {
      return dir / CONFIG_DAT;
    }
    return {};
  }

  std::string error;
};

StartupCheck refuse(const fs::path& cwd, const std::string& reason, const fs::path& board = {}) {
  std::string error = "You can only run wwivconfig from the main BBS directory.\n";
  error += "Current directory: " + cwd.string() + "\n";
  error += reason + "\n";
  if (!board.empty()) {
    error += "Change to this directory and run wwivconfig again: " + board.string() + "\n";
  }
  error += "wwivconfig exited without changing anything.";
  return {StartupAction::Refuse, error};
}

void add_executable(std::vector<fs::path>& dirs, const fs::path& cwd, fs::path exe) {
  if (exe.empty()) {
    return;
  }
  exe = cwd / exe;
  // Follow symlink chains one at a time. An installed wwivconfig may be a
  // symlink from the BBS directory to a build directory, and the BBS
  // directory is the one we need to find.
  for (int i = 0; i < 40; ++i) {
    dirs.push_back(physical_dir(cwd, exe.parent_path()));
    std::error_code ec;
    if (!fs::is_symlink(fs::symlink_status(exe, ec)) || ec) {
      break;
    }
    const auto target = fs::read_symlink(exe, ec);
    if (ec) {
      break;
    }
    exe = exe.parent_path() / target;
  }
}

} // namespace

StartupCheck check_startup(const fs::path& cwd, const fs::path& bbsdir,
                           const std::vector<fs::path>& executable_dirs) {
  if (cwd.empty()) {
    return refuse(cwd, "Unable to determine the current directory.");
  }
  if (bbsdir.empty()) {
    return refuse(cwd, "The selected BBS directory (--bbsdir or WWIV_DIR) is empty.");
  }
  const auto current = physical_dir(cwd);
  const auto selected = cwd / bbsdir;
  std::error_code ec;
  if (!fs::is_directory(selected, ec) || ec) {
    return refuse(current,
                  "The selected BBS directory (--bbsdir or WWIV_DIR) is not a directory: " +
                      physical_dir(cwd, bbsdir).string());
  }
  const auto board = physical_dir(cwd, bbsdir);
  ec.clear();
  if (!fs::equivalent(current, board, ec) || ec) {
    return refuse(current, "The selected BBS directory (--bbsdir or WWIV_DIR) is different.",
                  board);
  }

  Probe probe;
  // Use the same check as before for opening an existing board.
  for (const auto* name : {CONFIG_DAT, CONFIG_JSON}) {
    ec.clear();
    if (fs::exists(board / name, ec)) {
      return {StartupAction::OpenExisting, {}};
    }
  }

  if (const auto p = probe.config(board); !p.empty()) {
    return refuse(current, "Found an existing BBS configuration: " + p.string() +
                               ". Restore the missing configuration or its link target.");
  }
  if (const auto p = probe.data(board); !p.empty()) {
    return refuse(current, "Found existing BBS data: " + p.string() +
                               ". wwivconfig will not create a new board over existing data. "
                               "Restore the missing config.json or config.dat, or run wwivconfig "
                               "from the main BBS directory.");
  }

  // Check every parent, since WWIV has nested directories such as data/regions.
  for (auto parent = board.parent_path(); !parent.empty(); parent = parent.parent_path()) {
    if (const auto p = probe.nearby_config(parent); !p.empty()) {
      return refuse(current, "Found an existing BBS configuration: " + p.string(), parent);
    }
    // The immediate parent may be a board whose configuration is missing.
    if (parent == board.parent_path()) {
      if (const auto p = probe.data(parent); !p.empty()) {
        return refuse(current, "Found existing BBS data: " + p.string(), parent);
      }
    }
    if (parent == parent.root_path()) {
      break;
    }
  }

  for (const auto& dir : executable_dirs) {
    if (dir.empty()) {
      continue;
    }
    const auto exe_dir = physical_dir(cwd, dir);
    if (const auto p = probe.nearby_config(exe_dir); !p.empty()) {
      return refuse(current,
                    "This wwivconfig belongs to an existing BBS: " + p.string() +
                        ".\nTo create a separate new board, unpack WWIV into a new directory "
                        "and run its own wwivconfig there.",
                    exe_dir);
    }
  }

  if (!probe.error.empty()) {
    return refuse(current, probe.error);
  }
  return {StartupAction::Initialize, {}};
}

std::vector<fs::path> executable_directories(const char* argv0, const fs::path& cwd) {
  std::vector<fs::path> dirs;
  if (cwd.empty()) {
    return dirs;
  }

  const fs::path invoked = argv0 ? fs::path(argv0) : fs::path();
  if (!invoked.empty()) {
    const auto text = invoked.string();
    bool has_directory = text.find('/') != std::string::npos;
#ifdef _WIN32
    has_directory = has_directory || text.find('\\') != std::string::npos;
#endif
    if (has_directory) {
      add_executable(dirs, cwd, invoked);
    } else {
#ifdef _WIN32
      constexpr char delimiter = ';';
      const std::vector<std::string> candidates = {text, text + ".exe"};
#else
      constexpr char delimiter = ':';
      const std::vector<std::string> candidates = {text};
#endif
      auto paths = wwiv::os::environment_variable("PATH");
#ifdef _WIN32
      paths = "." + std::string(1, delimiter) + paths;
#endif
      size_t start = 0;
      bool found = false;
      // An empty or unset PATH on POSIX does not mean the current directory.
      while (!paths.empty() && !found && start <= paths.size()) {
        const auto end = paths.find(delimiter, start);
        auto entry =
            paths.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const fs::path dir = entry.empty() ? cwd : cwd / fs::path(entry);
        for (const auto& name : candidates) {
          std::error_code ec;
          const auto status = fs::symlink_status(dir / name, ec);
          if (fs::is_symlink(status) || fs::is_regular_file(status)) {
#ifndef _WIN32
            if (::access((dir / name).c_str(), X_OK) != 0) {
              continue;
            }
#endif
            add_executable(dirs, cwd, dir / name);
            found = true;
            break;
          }
        }
        if (end == std::string::npos) {
          break;
        }
        start = end + 1;
      }
    }
  }

#if defined(_WIN32)
  std::vector<wchar_t> buffer(32768);
  const auto size = ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (size > 0 && size < buffer.size()) {
    add_executable(dirs, cwd, fs::path(std::wstring(buffer.data(), size)));
  }
#elif defined(__linux__)
  std::error_code ec;
  const auto exe = fs::read_symlink("/proc/self/exe", ec);
  if (!ec) {
    add_executable(dirs, cwd, exe);
  }
#endif
  return dirs;
}

} // namespace wwiv::wwivconfig
