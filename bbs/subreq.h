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
/**************************************************************************/
#ifndef INCLUDED_BBS_SUBREQ_H
#define INCLUDED_BBS_SUBREQ_H

#include <cstdint>
#include <optional>
#include <string>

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
};

/** Parses a line of subs.lst. Returns nullopt if it isn't a sub. */
std::optional<subs_lst_entry_t> parse_subs_lst_line(const std::string& line);

void sub_xtr_del(int n, int nn, int f);
/**
 * Adds a new sub network reference to the network n
 * Returns true on success, false if aborted.
 */
bool sub_xtr_add(int n, int nn);

#endif
