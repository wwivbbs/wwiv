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

#include "sdk/net/subs_lst.h"

#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/filenames.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::sdk::net {

std::optional<subs_lst_entry_t> parse_subs_lst_line(const std::string& line) {
  if (line.empty() || static_cast<unsigned char>(line.front()) <= ' ') {
    return std::nullopt;
  }
  constexpr std::string_view blank = " \t";
  const std::string_view s{line};
  const auto type_end = s.find_first_of(blank);
  const auto host_start = s.find_first_not_of(blank, type_end);
  if (host_start == std::string_view::npos) {
    return std::nullopt;
  }
  const auto host_end = s.find_first_of(blank, host_start);
  if (host_end == std::string_view::npos || host_end + 1 == s.size()) {
    return std::nullopt;
  }

  subs_lst_entry_t e{};
  e.stype = s.substr(0, type_end);
  // WWIV stores sub hosts as int16_t. Don't let an out-of-range host become
  // a different, valid node.
  const auto host = to_number<int32_t>(std::string(s.substr(host_start, host_end - host_start)));
  e.host = host > 0 && host <= std::numeric_limits<int16_t>::max() ? static_cast<int16_t>(host)
                                                                   : int16_t{0};

  auto rest = s.substr(host_end + 1);
  const auto skip_blanks = [&] {
    const auto n = std::min(rest.find_first_not_of(blank), rest.size());
    rest.remove_prefix(n);
    return n;
  };
  // With 4 or more blanks here the options column is empty.
  if (skip_blanks() < 4) {
    const auto options = rest.substr(0, rest.find_first_of(blank));
    for (const auto c : options) {
      switch (c) {
      case 'T':
        e.options |= OPTION_NO_TAG;
        break;
      case 'R':
        e.options |= OPTION_AUTO;
        break;
      case 'G':
        e.options |= OPTION_GATED;
        break;
      case 'N':
        e.options |= OPTION_NETVAL;
        break;
      case 'A':
        e.options |= OPTION_ANSI;
        break;
      default:
        break;
      }
    }
    rest.remove_prefix(options.size());
    skip_blanks();
  }
  e.description = rest;
  return e;
}

std::optional<std::pair<int16_t, std::string>> parse_subs_category_line(const std::string& line) {
  const auto s = StringTrim(std::string_view(line));
  size_t i = 0;
  int n = 0;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
    n = n * 10 + (s[i] - '0');
    if (n > 32767) {
      return std::nullopt;
    }
    ++i;
  }
  if (i == 0 || i >= s.size() || s[i] != '.') {
    return std::nullopt;
  }
  ++i;
  if (i < s.size() && s[i] != ' ' && s[i] != '\t') {
    return std::nullopt;
  }
  const auto name = StringTrim(std::string_view(s).substr(i));
  if (name.empty()) {
    return std::nullopt;
  }
  return std::make_pair(static_cast<int16_t>(n), name);
}

std::map<int16_t, std::string> load_subs_categories(const std::filesystem::path& netdir) {
  std::map<int16_t, std::string> categories;
  TextFile file(FilePath(netdir, CATEG_NET), "rt");
  if (!file.IsOpen()) {
    return categories;
  }
  std::string line;
  while (file.ReadLine(&line)) {
    if (const auto c = parse_subs_category_line(line)) {
      categories[c->first] = c->second;
    }
  }
  return categories;
}

subs_lst_t load_subs_lst(const std::filesystem::path& netdir) {
  subs_lst_t result;
  result.categories = load_subs_categories(netdir);
  int16_t category = 0;
  for (auto i = 0; i < 256; i++) {
    const std::string name = i ? StrCat(SUBS_NOEXT, ".", i) : SUBS_LST;
    TextFile file(FilePath(netdir, name), "r");
    if (!file) {
      break;
    }
    result.found = true;
    std::string line;
    while (file.ReadLine(&line)) {
      if (!line.empty() && line.back() == '\r') {
        line.pop_back();
      }
      if (auto entry = parse_subs_lst_line(line)) {
        entry->category = category;
        result.entries.push_back(std::move(*entry));
        continue;
      }
      if (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
        if (const auto c = parse_subs_category_line(line)) {
          category = c->first;
          result.categories.try_emplace(category, c->second);
        } else if (iequals(StringTrim(std::string_view(line)), "Uncategorized Subs")) {
          category = 0;
        }
      }
    }
  }
  return result;
}

std::string subs_lst_flags(int options) {
  std::string flags;
  if (options & OPTION_ANSI) {
    flags += 'A';
  }
  if (options & OPTION_GATED) {
    flags += 'G';
  }
  if (options & OPTION_NETVAL) {
    flags += 'N';
  }
  if (options & OPTION_AUTO) {
    flags += 'R';
  }
  if (options & OPTION_NO_TAG) {
    flags += 'T';
  }
  return flags;
}

} // namespace wwiv::sdk::net
