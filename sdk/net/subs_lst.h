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

#ifndef INCLUDED_SDK_NET_SUBS_LST_H
#define INCLUDED_SDK_NET_SUBS_LST_H

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wwiv::sdk::net {

constexpr int OPTION_AUTO = 0x0001;
constexpr int OPTION_NO_TAG = 0x0002;
constexpr int OPTION_GATED = 0x0004;
constexpr int OPTION_NETVAL = 0x0008;
constexpr int OPTION_ANSI = 0x0010;

/** A sub in a network's subs.lst: "type host options description". */
struct subs_lst_entry_t {
  std::string stype;
  int16_t host{0};
  // OPTION_* flags
  int options{0};
  std::string description;
  // From the section heading above the sub (0 = uncategorized).
  int16_t category{0};
};

/** Parses a line of subs.lst. Returns nullopt if it isn't a sub. */
std::optional<subs_lst_entry_t> parse_subs_lst_line(const std::string& line);

/** Parses a category line such as " 11.  Hobbies" from subs.lst or categ.net. */
std::optional<std::pair<int16_t, std::string>> parse_subs_category_line(const std::string& line);

/** Reads categ.net. Returns an empty map if the file doesn't exist. */
std::map<int16_t, std::string> load_subs_categories(const std::filesystem::path& netdir);

struct subs_lst_t {
  bool found{false};
  std::vector<subs_lst_entry_t> entries;
  std::map<int16_t, std::string> categories;
};

/** Reads subs.lst, subs.1, subs.2, ... (stopping at the first missing file) and categ.net. */
subs_lst_t load_subs_lst(const std::filesystem::path& netdir);

/** Returns the flags as written in subs.lst, such as "GRT". */
std::string subs_lst_flags(int options);

} // namespace wwiv::sdk::net

#endif
