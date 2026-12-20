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
#include "sdk/files/tic_auto_add.h"

#include "core/file.h"
#include "core/inifile.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "fmt/format.h"
#include "sdk/config.h"
#include "sdk/files/tic.h"
#include "sdk/net/net.h"
#include <algorithm>
#include <map>
#include <cctype>
#include <string>
#include <system_error>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::strings;
using namespace wwiv::sdk::net;

namespace wwiv::sdk::files {

// Directory names are limited to 40 characters in the directory editor.
static constexpr std::size_t kMaxDirNameLength = 40;
// The .dir base filename is limited to 8 characters (legacy directoryrec).
static constexpr std::size_t kMaxDirFilenameLength = 8;
// The directory editor allows AREA_TAGs up to 60 characters.
static constexpr std::size_t kMaxAreaTagLength = 60;

tic_auto_add_settings_t LoadTicAutoAddSettings(const Config& config, const Network& net) {
  tic_auto_add_settings_t s;
  s.max_dirs = config.max_dirs();
  s.base_path = config.dloadsdir() / "tic";
  if (!net.settings.auto_add || net.settings.auto_add_ini.empty()) {
    return s;
  }
  const auto ini_path = net.dir / net.settings.auto_add_ini;

  // The opt-in is read from the [tic] section only, so a sysop who enabled
  // auto_add for EchoMail subs does not get file areas created unexpectedly.
  const IniFile tic_ini(ini_path, "tic");
  if (!tic_ini.IsOpen() || !tic_ini.value<bool>("auto_add", false)) {
    return s;
  }
  s.enabled = true;

  // Other keys: [tic] first, then [backbone], then the defaults above.
  const IniFile ini(ini_path, {"tic", "backbone"});
  if (auto path = StringTrim(ini.value<std::string>("path", "")); !path.empty()) {
    std::filesystem::path p(path);
    if (p.is_relative()) {
      p = config.root_directory() / p;
    }
    s.base_path = p.lexically_normal();
  }
  if (auto acs = StringTrim(ini.value<std::string>("acs", "")); !acs.empty()) {
    s.acs = acs;
  }
  if (const auto maxfiles = ini.value<int>("maxfiles", s.maxfiles);
      maxfiles > 0 && maxfiles <= 65535) {
    s.maxfiles = static_cast<uint16_t>(maxfiles);
  }
  s.conf = StringTrim(ini.value<std::string>("conf", ""));

  // Optional FILEBONE.NA with friendly area descriptions. The key is read from
  // [tic] only; it defaults to filebone.na in the network directory.
  auto na_name = StringTrim(tic_ini.value<std::string>("filebone_na", ""));
  if (na_name.empty()) {
    na_name = "filebone.na";
  }
  std::filesystem::path na_path(na_name);
  if (na_path.is_relative()) {
    na_path = net.dir / na_path;
  }
  if (!File::Exists(na_path)) {
    // Case-sensitive file systems may have FILEBONE.NA instead.
    const auto upper = na_path.parent_path() / ToStringUpperCase(na_path.filename().string());
    if (upper != na_path && File::Exists(upper)) {
      na_path = upper;
    }
  }
  if (File::Exists(na_path)) {
    TextFile na(na_path, "rt");
    if (na.IsOpen()) {
      s.area_descriptions = ParseFileboneNa(na.ReadFileIntoVector());
      LOG(INFO) << "Loaded " << s.area_descriptions.size() << " file area descriptions from "
                << na_path.string();
    }
  }
  return s;
}

static bool is_reserved_device_name(const std::string& name) {
  auto stem = ToStringUpperCase(name.substr(0, name.find('.')));
  while (!stem.empty() && stem.back() == ' ') {
    stem.pop_back();
  }
  static const std::vector<std::string> reserved{"CON", "PRN", "AUX", "NUL"};
  if (std::find(reserved.begin(), reserved.end(), stem) != reserved.end()) {
    return true;
  }
  if (stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) &&
      stem[3] >= '0' && stem[3] <= '9') {
    return true;
  }
  return false;
}

bool IsSafeTicAreaTag(const std::string& tag) {
  if (tag.empty() || tag.size() > kMaxAreaTagLength) {
    return false;
  }
  if (tag.front() == '.' || tag.back() == '.') {
    return false;
  }
  for (const auto ch : tag) {
    const auto c = static_cast<unsigned char>(ch);
    if (std::isalnum(c)) {
      continue;
    }
    switch (c) {
    case '.':
    case '_':
    case '-':
    case '+':
    case '#':
    case '@':
    case '!':
    case '$':
    case '%':
    case '&':
    case '~':
      continue;
    default:
      return false;
    }
  }
  return !is_reserved_device_name(tag);
}

// Makes a path comparable: no trailing separator, lexically normal.
static std::string normalize_path(const std::string& p) {
  auto s = std::filesystem::path(p).lexically_normal().string();
  while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) {
    s.pop_back();
  }
  return s;
}

static bool same_path(const std::string& a, const std::string& b) {
#ifdef _WIN32
  return iequals(normalize_path(a), normalize_path(b));
#else
  return normalize_path(a) == normalize_path(b);
#endif
}

// The .dir base filename for an AREA_TAG: the tag in lowercase, without '.',
// cut to 8 characters. The tag has already passed IsSafeTicAreaTag, so the
// result is a plain filename.
std::string TicAreaTagToDirFilename(const std::string& tag) {
  std::string fn;
  for (const auto ch : StringTrim(tag)) {
    if (ch == '.') {
      continue;
    }
    fn.push_back(to_lower_case_char(ch));
  }
  if (fn.size() > kMaxDirFilenameLength) {
    fn.resize(kMaxDirFilenameLength);
  }
  return fn;
}

std::map<std::string, std::string> ParseFileboneNa(const std::vector<std::string>& lines) {
  std::map<std::string, std::string> out;
  for (const auto& raw : lines) {
    const auto line = StringTrim(raw);
    if (line.empty() || line.front() == '%' || line.front() == '#' || line.front() == ';') {
      continue;
    }
    const auto tokens = SplitString(line, " \t", true);
    if (tokens.empty()) {
      continue;
    }
    std::string tag;
    std::size_t desc_start = 0;
    if (iequals(tokens[0], "group")) {
      continue;
    }
    if (iequals(tokens[0], "area")) {
      // Area <TAG> <level> <flags> <Description...>
      if (tokens.size() < 2) {
        continue;
      }
      tag = tokens[1];
      desc_start = 4;
    } else {
      // Plain <TAG> <Description...>
      tag = tokens[0];
      desc_start = 1;
    }
    std::string desc;
    for (auto i = desc_start; i < tokens.size(); i++) {
      if (!desc.empty()) {
        desc.push_back(' ');
      }
      desc.append(tokens[i]);
    }
    if (desc.empty()) {
      continue;
    }
    out.emplace(ToStringLowerCase(tag), desc);
  }
  return out;
}

// Picks a path under base_path for the tag that no existing directory uses.
static std::optional<std::filesystem::path> unique_path(const Dirs& dirs,
                                                        const std::filesystem::path& base_path,
                                                        const std::string& tag) {
  const auto dirname = ToStringLowerCase(tag);
  const auto in_use = [&](const std::filesystem::path& p) {
    for (const auto& d : dirs.dirs()) {
      if (same_path(d.path, p.string())) {
        return true;
      }
    }
    return false;
  };
  auto candidate = base_path / dirname;
  if (!in_use(candidate)) {
    return candidate;
  }
  for (auto i = 2; i < 10000; i++) {
    candidate = base_path / fmt::format("{}_{}", dirname, i);
    if (!in_use(candidate)) {
      return candidate;
    }
  }
  return std::nullopt;
}

static std::string clean_name(const std::string& in) {
  std::string name;
  for (const auto ch : in) {
    const auto c = static_cast<unsigned char>(ch);
    // Drop control characters; keep everything else, including high-bit CP437.
    if (c >= 0x20 && c != 0x7f) {
      name.push_back(ch);
    }
  }
  name = StringTrim(name);
  if (name.size() > kMaxDirNameLength) {
    name.resize(kMaxDirNameLength);
    name = StringTrim(name);
  }
  return name;
}

// Name for a new directory: the FILEBONE.NA description, else the TIC AreaDesc,
// else the AREA_TAG.
static std::string directory_name_for(const Tic& tic, const std::string& tag,
                                      const tic_auto_add_settings_t& settings) {
  if (const auto it = settings.area_descriptions.find(ToStringLowerCase(tag));
      it != settings.area_descriptions.end()) {
    if (auto name = clean_name(it->second); !name.empty()) {
      return name;
    }
  }
  if (auto name = clean_name(tic.area_description); !name.empty()) {
    return name;
  }
  return clean_name(tag);
}

// Makes sure path exists as a directory.
static bool ensure_directory(const std::filesystem::path& path, const std::string& tag) {
  std::error_code ec;
  if (std::filesystem::exists(path, ec) && !std::filesystem::is_directory(path, ec)) {
    LOG(ERROR) << "Not auto adding file area for AREA_TAG '" << tag << "': " << path.string()
               << " exists and is not a directory.";
    return false;
  }
  if (!File::mkdirs(path) || !File::is_directory(path)) {
    LOG(ERROR) << "Not auto adding file area for AREA_TAG '" << tag << "': unable to create "
               << path.string();
    return false;
  }
  return true;
}

std::optional<directory_t> AutoAddFileAreaForTic(Dirs& dirs, const Tic& tic,
                                                 const Network& net,
                                                 [[maybe_unused]] const std::filesystem::path& datadir,
                                                 const tic_auto_add_settings_t& settings) {
  if (!settings.enabled) {
    return std::nullopt;
  }
  const auto tag = StringTrim(tic.area);
  if (!IsSafeTicAreaTag(tag)) {
    LOG(ERROR) << "Not auto adding file area: unsafe or empty AREA_TAG: '" << tic.area << "'";
    return std::nullopt;
  }
  const auto filename = TicAreaTagToDirFilename(tag);
  if (filename.empty()) {
    LOG(ERROR) << "Not auto adding file area: AREA_TAG '" << tag
               << "' does not make a usable directory filename.";
    return std::nullopt;
  }

  // If a directory with this filename already exists, reuse it: attach the
  // AREA_TAG, keep its name and path, and toss the file into it.
  if (dirs.exists(filename)) {
    auto& d = dirs.dir(filename);
    const auto had_tag = std::any_of(d.area_tags.begin(), d.area_tags.end(), [&](const auto& a) {
      return iequals(a.area_tag, tag) && a.net_uuid == net.uuid;
    });
    if (!had_tag) {
      dir_area_t area;
      area.area_tag = tag;
      area.net_uuid = net.uuid;
      d.area_tags.emplace_back(area);
      if (!dirs.Save()) {
        d.area_tags.pop_back();
        LOG(ERROR) << "Not auto adding file area for AREA_TAG '" << tag
                   << "': unable to save dirs.json.";
        return std::nullopt;
      }
      LOG(INFO) << "Attached AREA_TAG " << tag << " to existing file area '" << d.name << "' ("
                << d.filename << ")";
    }
    if (!d.path.empty() && !ensure_directory(d.path, tag)) {
      return std::nullopt;
    }
    return d;
  }

  if (settings.max_dirs > 0 && dirs.size() >= settings.max_dirs) {
    LOG(ERROR) << "Not auto adding file area for AREA_TAG '" << tag << "': the maximum of "
               << settings.max_dirs << " directories has been reached. Increase the maximum "
               << "number of dirs in wwivconfig.";
    return std::nullopt;
  }

  const auto path = unique_path(dirs, settings.base_path, tag);
  if (!path) {
    LOG(ERROR) << "Not auto adding file area for AREA_TAG '" << tag
               << "': unable to find an unused directory path.";
    return std::nullopt;
  }
  if (!ensure_directory(path.value(), tag)) {
    return std::nullopt;
  }

  directory_t d{};
  d.name = directory_name_for(tic, tag, settings);
  d.filename = filename;
  d.path = File::EnsureTrailingSlash(path.value());
  d.acs = settings.acs;
  d.maxfiles = settings.maxfiles;
  d.mask = 0;
  dir_area_t area;
  area.area_tag = tag;
  area.net_uuid = net.uuid;
  d.area_tags.emplace_back(area);
  if (!settings.conf.empty()) {
    d.conf.from_string(settings.conf);
  }

  if (!dirs.insert(dirs.size(), d)) {
    LOG(ERROR) << "Not auto adding file area for AREA_TAG '" << tag
               << "': unable to add the directory.";
    return std::nullopt;
  }
  if (!dirs.Save()) {
    dirs.erase(dirs.size() - 1);
    LOG(ERROR) << "Not auto adding file area for AREA_TAG '" << tag
               << "': unable to save dirs.json.";
    return std::nullopt;
  }
  LOG(INFO) << "Auto added file area '" << d.name << "' (" << d.filename << ") at " << d.path
            << " for AREA_TAG: " << tag;
  return d;
}

} // namespace wwiv::sdk::files
