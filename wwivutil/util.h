/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                Copyright (C)2018-2022, WWIV Software Services          */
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
#ifndef INCLUDED_WWIVUTIL_UTIL_H
#define INCLUDED_WWIVUTIL_UTIL_H

#include "sdk/msgapi/type2_pack.h"
#include <expected>
#include <ostream>
#include <string>

namespace wwiv::wwivutil {

void dump_char(std::ostream& out, char ch);

// Displays the result of packing mail or a sub, and returns the exit code for it.
int show_pack_result(const std::expected<sdk::msgapi::pack_result_t, std::string>& result);

} // namespace 

#endif
