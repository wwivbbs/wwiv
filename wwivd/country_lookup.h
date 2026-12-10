/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2026, WWIV Software Services             */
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

#include <string>

namespace wwiv::wwivd {

// True when the CC server setting names an HTTP country API (http:// or https://) rather than a
// DNS zone like zz.countries.nerd.dk.
bool is_http_cc_server(const std::string& server);

// The ISO 3166-1 numeric code for an alpha-2 code ("US" is 840), or 0 when unknown.
int iso3166_numeric(const std::string& alpha2);

// The numeric country code from a JSON answer carrying the alpha-2 code as location.country,
// as https://api.internetdata.io/<ip> does, or 0 when it has none.
int country_code_from_json(const std::string& body);

// Looks up address at <server>/<address> and returns its ISO 3166-1 numeric country code, or 0
// on any error, so a lookup that fails never blocks a caller.
int get_http_cc(const std::string& address, const std::string& server);

} // namespace wwiv::wwivd

#endif
