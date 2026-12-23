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
#ifndef __INCLUDED_BBS_SUBEDIT_H__
#define __INCLUDED_BBS_SUBEDIT_H__

#include "sdk/net/net.h"
#include "sdk/subxtr.h"
#include <string>

void boardedit();

// Returns the FTN address to show as the host of a networked sub in //BE.
// The uplink is kept in the n<ECHOTAG>.net subscriber file, since
// subboard_network_data_t::ftn_uplinks is not saved in subs.json.
std::string FtnSubHostDisplay(const wwiv::sdk::net::Network& net,
                             const wwiv::sdk::subboard_network_data_t& sn);

#endif  // __INCLUDED_BBS_SUBEDIT_H__
