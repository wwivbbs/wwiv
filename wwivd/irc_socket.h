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
#ifndef INCLUDED_WWIVD_IRC_SOCKET_H
#define INCLUDED_WWIVD_IRC_SOCKET_H

#include "core/net.h"
#include <chrono>
#include <cstddef>
#include <expected>
#include <stop_token>
#include <string>
#include <utility>

namespace wwiv::wwivd {

/** How long to wait for each step of connecting, and to send. */
inline constexpr std::chrono::seconds IRC_SOCKET_TIMEOUT{10};

/**
 * A TCP connection to an IRC server that only waits when it's told to. All
 * waits, including those to connect, end soon after a stop is requested.
 */
class IrcSocket final {
public:
  /** Connects, or returns why it couldn't. */
  [[nodiscard]] static std::expected<IrcSocket, std::string> connect(const std::string& server,
                                                                     int port,
                                                                     std::stop_token st);

  /** Returns how much was read, which is 0 if nothing has arrived; or why it's closed. */
  [[nodiscard]] std::expected<std::size_t, std::string> receive(char* data, std::size_t size);
  /** Returns how much was sent, which is 0 if there's no room; or why it's closed. */
  [[nodiscard]] std::expected<std::size_t, std::string> send(const char* data, std::size_t size);

  /** Wait until there may be something to read, or room to send. False if there isn't in time, or it's stopped. */
  [[nodiscard]] bool wait_readable(std::chrono::milliseconds timeout) const;
  [[nodiscard]] bool wait_writable(std::chrono::milliseconds timeout) const;

private:
  IrcSocket(core::SocketHandle sock, std::stop_token st)
      : sock_(std::move(sock)), st_(std::move(st)) {}

  core::SocketHandle sock_;
  std::stop_token st_;
};

} // namespace wwiv::wwivd

#endif
