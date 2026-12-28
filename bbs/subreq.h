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

#include "sdk/net/subs_lst.h"

using wwiv::sdk::net::OPTION_ANSI;
using wwiv::sdk::net::OPTION_AUTO;
using wwiv::sdk::net::OPTION_GATED;
using wwiv::sdk::net::OPTION_NETVAL;
using wwiv::sdk::net::OPTION_NO_TAG;
using wwiv::sdk::net::parse_subs_lst_line;
using wwiv::sdk::net::subs_lst_entry_t;

void sub_xtr_del(int n, int nn, int f);
/**
 * Adds a new sub network reference to the network n
 * Returns true on success, false if aborted.
 */
bool sub_xtr_add(int n, int nn);

#endif
