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
#ifndef INCLUDED_WWIVD_SHUTDOWN_H
#define INCLUDED_WWIVD_SHUTDOWN_H

#include "sdk/config.h"
#include "sdk/wwivd_config.h"
#include "wwivd/node_manager.h"
#include "wwivd/sessions.h"
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace wwiv::wwivd {

/**
 * Gives the callers who are online time to finish before Sessions::stop()
 * hangs them up. Nothing new starts from here on. Sends each WWIV node an
 * instance message, then waits for every session thread to end, up to
 * c.shutdown_grace_seconds (an hour at most) or until hurry returns true.
 *
 * Callers that can't be told, such as those on another BBS or @telnet:, and
 * network callouts get the same time. wwivd's own menu ends by itself.
 */
void WarnAndWait(const sdk::Config& config, const sdk::wwivd_config_t& c,
                 const std::map<const std::string, std::shared_ptr<NodeManager>>& nodes,
                 Sessions& sessions, const std::function<bool()>& hurry);

} // namespace wwiv::wwivd

#endif
