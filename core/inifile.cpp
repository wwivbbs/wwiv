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
#include "core/inifile.h"
#include "core/file.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/textfile.h"
#include <cctype>
#include <cstddef>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>

using namespace wwiv::strings;

namespace wwiv::core {

namespace {
/**
 * Reads a specified value from INI file data. The
 * name of the value to read is contained in *value_name. If such a name
 * does not exist in this INI file subsection, then *val is nullptr, else *val
 * will be set to the string value of that value name. If *val has been set
 * to something, then this function returns 1, else it returns 0.
 */
bool StringToBoolean(const std::string& s) {
  if (s.empty()) {
    return false;
  }
  const auto ch = to_upper_case<char>(s.front());
  return ch == 'Y' || ch == 'T' || ch == '1';
}

// Strips an inline `;` comment from an unquoted INI value.
// A `;` starts a comment only when outside double quotes and either at the
// start of the value or immediately preceded by whitespace (so ANSI/pipe
// sequences like `|[10;10HPW:` are preserved while `BAR  ; BAZ` strips `; BAZ`).
std::string StripUnquotedComment(std::string value) {
  bool in_quotes = false;
  for (std::size_t i = 0; i < value.size(); ++i) {
    if (value[i] == '"') {
      in_quotes = !in_quotes;
    } else if (!in_quotes && value[i] == ';' &&
               (i == 0 || std::isspace(static_cast<unsigned char>(value[i - 1])))) {
      value.erase(i);
      StringTrimEnd(&value);
      break;
    }
  }
  return value;
}

} // namespace {}

static bool ParseIniFile(const std::filesystem::path& filename, std::map<std::string, std::string>& data) {
  if (!File::Exists(filename)) {
    // No need to try to open a file that does not exist.
    return false;
  }

  data.clear();
  TextFile file(filename, "rt");
  if (!file.IsOpen()) {
    return false;
  }

  bool in_multiline_string = false;
  std::string full_key;
  std::string section;
  std::string line;
  while (file.ReadLine(&line)) {
    StringTrim(&line);
    if (line.empty()) {
      continue;
    }

    if (in_multiline_string) {
      // We use whole line here for the value.
      if (const auto end = line.find(R"(""")"); end != std::string::npos) {
        line = line.substr(0, end);
        in_multiline_string = false;
      }
      auto& existing_value = data[full_key];
      if (!existing_value.empty()) {
        existing_value.append("\r\n");
      }
      existing_value.append(line);
      continue;
    }
    if (line.front() == '[' && line.back() == ']') {
      // Section header.
      section = line.substr(1, line.size() - 2);
    } else {
      // Not a section.
      if (line.front() == ';') {
        continue;
      }

      const auto equals = line.find('=');
      if (equals == std::string::npos) {
        // not a line of the form full_key = value [; comment]
        continue;
      }
      if (const auto semi = line.find(';'); semi != std::string::npos && semi < equals) {
        continue;
      }
      const auto partial_key = StringTrim(line.substr(0, equals));
      auto value = StringTrim(line.substr(equals + 1));
      if (starts_with(value, R"(""")")) {
        // We have a multi-line string here (or a single-line triple-quoted string).
        value = value.substr(3);
        if (const auto end = value.find(R"(""")"); end != std::string::npos) {
          value = value.substr(0, end);
        } else {
          in_multiline_string = true;
        }
      } else if (value.size() >= 2 && value.front() == '"') {
        if (const auto end_quote = value.find('"', 1); end_quote != std::string::npos) {
          const auto trailing = StringTrim(value.substr(end_quote + 1));
          if (trailing.empty() || trailing.front() == ';') {
            value = value.substr(1, end_quote - 1);
          } else if (value.back() == '"') {
            value = value.substr(1, value.size() - 2);
          } else {
            value = StripUnquotedComment(std::move(value));
          }
        } else {
          value = StripUnquotedComment(std::move(value));
        }
      } else {
        value = StripUnquotedComment(std::move(value));
      }
      full_key = StrCat(section, ".", partial_key);
      data[full_key] = value;
    }
  }
  return true;
}

IniFile::IniFile(std::filesystem::path filename, std::string_view section)
    : IniFile(filename, {section}) {}

IniFile::IniFile(std::filesystem::path filename, std::string_view section0,
                 std::string_view section1)
    : IniFile(filename, {section0, section1}) {}

IniFile::IniFile(std::filesystem::path filename,
                 const std::initializer_list<std::string_view> sections)
  : path_(std::move(filename)) {
  // Can't use initializer_list to go from const string -> vector<string>
  // and can't use vector<const string>
  for (const auto& s : sections) {
    sections_.emplace_back(s);
  }
  open_ = ParseIniFile(path_, data_);
}

IniFile::~IniFile() {
  open_ = false;
}

/* Close is now a NOP */
// ReSharper disable once CppMemberFunctionMayBeStatic
void IniFile::Close() noexcept {
}

std::optional<std::string> IniFile::GetValue(const std::string& raw_key) const {
  for (const auto& section : sections_) {
    const auto full_key = StrCat(section, ".", raw_key);
    if (const auto & it = data_.find(full_key); it != data_.end()) {
      return it->second;
    }
  }
  return std::nullopt;
}

std::string IniFile::
GetStringValue(const std::string& key, const std::string& default_value) const {
  if (const auto s = GetValue(key)) {
    return s.value();
  }
  return default_value;
}

bool IniFile::GetBooleanValue(const std::string& key, bool default_value) const {
  if (const auto s = GetValue(key)) {
    return StringToBoolean(s.value());
  }
  return default_value;
}

long IniFile::GetNumericValueT(const std::string& key, long default_value) const {
  if (const auto s = GetValue(key)) {
    return wwiv::strings::to_number<long>(s.value());
  }
  return default_value;
}

std::string IniFile::full_pathname() const noexcept {
  try {
    return path_.string();
  } catch (const std::exception& e) {
    DLOG(FATAL) << "IniFile::full_pathname() threw exception: " << e.what();
  } catch (...) {
    DLOG(FATAL) << "IniFile::full_pathname() threw exception";
  }
  return {};
}

[[nodiscard]] std::vector<int> IniFile::GetIntList(const std::string& key) const {
  const auto s = GetStringValue(key, "");
  if (s.empty()) {
    return {};
  }
  auto list = SplitString(s, ",");
  std::vector<int> out;
  out.reserve(list.size());
  for (const auto& i : list) {
    out.push_back(wwiv::strings::to_number<long>(i));
  }
  return out;
} 


template <>
std::string IniFile::value<std::string>(const std::string& key,
                                        const std::string& default_value) const {
  return GetStringValue(key, default_value);
}

template <>
std::string IniFile::value<std::string>(const std::string& key) const {
  return GetStringValue(key, "");
}

template <>
bool IniFile::value<bool>(const std::string& key, const bool& default_value) const {
  return GetBooleanValue(key, default_value);
}

template <>
bool IniFile::value<bool>(const std::string& key) const {
  return GetBooleanValue(key, false);
}


} // namespace wwiv
