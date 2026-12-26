/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */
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
#ifndef INCLUDED_WWIVD_IRC_BRIDGE_H
#define INCLUDED_WWIVD_IRC_BRIDGE_H

#include "sdk/chat_line.h"
#include "sdk/config.h"
#include "sdk/irc_bridge.h"
#include "wwivd/irc_connection.h"
#include "wwivd/irc_session.h"
#include <functional>
#include <stop_token>
#include <string>

namespace wwiv::wwivd {
class Sessions;

/** Converts a line from IRC to one for chat, with text that's safe to display. */
[[nodiscard]] sdk::chat_line_t to_chat_line(const irc_chat_line_t& line);

/** Shows line to everyone in the chat channel, unless it's secured. */
void send_to_chat_channel(const sdk::Config& config, const sdk::irc_bridge_config_t& irc,
                          const sdk::chat_line_t& line);

/**
 * Passes lines between the BBS and IRC over one connection. Returns why it
 * ended, which is empty if that's because st asked it to.
 */
[[nodiscard]] std::string run_irc_connection(const std::stop_token& st, const sdk::Config& config,
                                             const sdk::irc_bridge_config_t& irc,
                                             IrcConnection& connection);

/**
 * Starts the thread that links a chat channel to IRC on sessions, if chat.ini
 * says to. config must outlive sessions.
 */
void start_irc_bridge(const sdk::Config& config, Sessions& sessions);

} // namespace wwiv::wwivd

#endif
