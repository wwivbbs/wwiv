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
#ifndef INCLUDED_SDK_PROTOCOLS_CEREAL_H
#define INCLUDED_SDK_PROTOCOLS_CEREAL_H

#include "core/cereal_utils.h"
// For chain_exec_mode_t, saved by name.
#include "sdk/chains_cereal.h"
#include "sdk/protocols.h"
#include <cereal/specialize.hpp>

CEREAL_SPECIALIZE_FOR_ALL_ARCHIVES(wwiv::sdk::protocol_driver_t,
                                   cereal::specialization::non_member_load_save_minimal);

namespace cereal {

template <class Archive>
std::string save_minimal(Archive const&, const wwiv::sdk::protocol_driver_t& t) {
  return to_enum_string<wwiv::sdk::protocol_driver_t>(
      t, {"none", "ascii", "xmodem", "xmodem_crc", "ymodem", "zmodem"});
}
template <class Archive>
void load_minimal(Archive const&, wwiv::sdk::protocol_driver_t& t, const std::string& s) {
  t = from_enum_string<wwiv::sdk::protocol_driver_t>(
      s, {"none", "ascii", "xmodem", "xmodem_crc", "ymodem", "zmodem"});
}

template <class Archive> void serialize(Archive& ar, wwiv::sdk::protocol_t& n) {
  SERIALIZE(n, description);
  SERIALIZE(n, internal);
  SERIALIZE(n, external);
  SERIALIZE(n, receive_command);
  SERIALIZE(n, send_command);
  SERIALIZE(n, receive_batch_command);
  SERIALIZE(n, send_batch_command);
  SERIALIZE(n, ok_exit_code);
  SERIALIZE(n, exec_mode);
  SERIALIZE(n, error_correcting);
  SERIALIZE(n, bimodem);
}

} // namespace cereal

#endif
