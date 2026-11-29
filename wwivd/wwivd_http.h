/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2017-2022, WWIV Software Services             */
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
#ifndef INCLUDED_WWIVD_WWIVD_HTTP_H
#define INCLUDED_WWIVD_WWIVD_HTTP_H

#include "wwivd/connection_data.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace httplib {
  struct Response;
  struct Request;
  class Server;
} // namespace httplib


namespace wwiv::wwivd {

void StatusHandler(std::map<const std::string, std::shared_ptr<NodeManager>>* nodes,
                   const wwiv::sdk::Config* config,
                   const httplib::Request&, httplib::Response& res);

void BlockingHandler(ConnectionData* data,
                     const httplib::Request&, httplib::Response& res);

void SysopHandler(ConnectionData* data,
                  const httplib::Request&, httplib::Response& res);

void LastOnHandler(ConnectionData* data,
                   const httplib::Request&, httplib::Response& res);

/** One line of gfiles/laston.txt, in either of the BBS's two formats. */
struct laston_entry_t {
  int64_t caller_num{0};
  std::string username;
  std::string time;
  std::string date;
  std::string city;
  std::string state;
  std::string country;
  std::string speed;
  int ontoday{0};
  std::string language;
};

/** Parses a laston.txt line (colors and all), or nullopt if it can't. */
[[nodiscard]] std::optional<laston_entry_t> ParseLastOnLine(const std::string& line);
/** Every line of filename that parses, oldest first. */
[[nodiscard]] std::vector<laston_entry_t> ParseLastOnFile(const std::filesystem::path& filename);
/**
 * The newest caller: the last non-empty line of filename, or nullopt if
 * there is none or it can't be parsed.
 */
[[nodiscard]] std::optional<laston_entry_t> LastCaller(const std::filesystem::path& filename);

} // namespace wwiv::wwivd

#endif
