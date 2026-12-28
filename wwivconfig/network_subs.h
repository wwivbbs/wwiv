/**************************************************************************/
/*                                                                        */
/*                  WWIV Initialization Utility Version 5                 */
/*               Copyright (C)2014-2022, WWIV Software Services           */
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

#ifndef INCLUDED_WWIVCONFIG_NETWORK_SUBS_H
#define INCLUDED_WWIVCONFIG_NETWORK_SUBS_H

#include "sdk/config.h"
#include "sdk/net/networks.h"

namespace wwiv::local::ui {
class CursesWindow;
}

/** Browses a WWIVnet network's subs.lst and adds the subs the sysop selects. */
void browse_network_subs(wwiv::local::ui::CursesWindow* window, const wwiv::sdk::Config& config,
                         wwiv::sdk::Networks& networks, int net_num);

#endif
