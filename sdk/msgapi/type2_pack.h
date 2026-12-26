/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*                Copyright (C)2026, WWIV Software Services               */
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
#ifndef INCLUDED_SDK_MSGAPI_TYPE2_PACK_H
#define INCLUDED_SDK_MSGAPI_TYPE2_PACK_H

#include <cstdint>
#include <expected>
#include <string>

namespace wwiv::sdk {
class Config;
}

namespace wwiv::sdk::msgapi {

struct pack_result_t {
  // Posts or mail whose text was kept.
  int num_messages{0};
  // Posts or mail that had no text to keep. They are kept, without text.
  int num_missing_text{0};
  // Size of the text file, in bytes.
  int64_t old_size{0};
  int64_t new_size{0};
};

/**
 * Rewrites msgs/email.dat with only the text that mail in data/email.dat uses. Everything else
 * about the mail stays as it was, and mail that shares its text still does.
 *
 * Returns what went wrong if the mail wasn't packed, in which case it hasn't changed.
 * Nothing else may use the mail while this runs, so the BBS and the network programs must be down.
 */
[[nodiscard]] std::expected<pack_result_t, std::string> pack_email(const Config& config,
                                                                   bool backup);

/**
 * Same as pack_email, for the message area with this base filename, such as "general".
 */
[[nodiscard]] std::expected<pack_result_t, std::string>
pack_sub(const Config& config, const std::string& filename, bool backup);

} // namespace wwiv::sdk::msgapi

#endif
