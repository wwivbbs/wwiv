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
#ifndef INCLUDED_WWIVD_COUNTRY_LOOKUP_H
#define INCLUDED_WWIVD_COUNTRY_LOOKUP_H

#include "core/clock.h"
#include "sdk/wwivd_config.h"
#include <filesystem>
#include <memory>
#include <string>

namespace wwiv::wwivd {

/** Finds which country an address is in. Every connection thread uses the same one. */
class CountryLookup {
public:
  virtual ~CountryLookup() = default;
  /**
   * The ISO 3166 numeric code of address's country, or 0 if it isn't known or
   * the lookup fails, so that a failure never blocks a caller.
   */
  [[nodiscard]] virtual int country(const std::string& address) = 0;
};

/**
 * The lookup that b.country_lookup picks, or null if it's off, isn't set up
 * right, or no countries are blocked. root is the BBS directory.
 */
[[nodiscard]] std::unique_ptr<CountryLookup>
create_country_lookup(const sdk::wwivd_blocking_t& b, const std::filesystem::path& root,
                      core::Clock& clock);

/** Looks countries up in an .mmdb file. */
[[nodiscard]] std::unique_ptr<CountryLookup>
create_database_lookup(const std::filesystem::path& file);

/** Asks a web service, and remembers what it says for a day. */
[[nodiscard]] std::unique_ptr<CountryLookup>
create_web_lookup(const sdk::country_web_service_t& service, core::Clock& clock);

/** The ISO 3166 numeric code for a two-letter one ("US" is 840), or 0 if there isn't one. */
[[nodiscard]] int iso3166_numeric(const std::string& alpha2);

} // namespace wwiv::wwivd

#endif
