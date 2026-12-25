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
#include "wwivd/irc_socket.h"

#include "core/scope_exit.h"
#include "core/strings.h"
#include <cerrno>
#include <chrono>
#include <string>
#include <utility>

#ifdef _WIN32
#include <WinSock2.h>
#include <WS2tcpip.h>
#else
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#endif

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::wwivd {

namespace {

bool would_block() {
#ifdef _WIN32
  const auto e = WSAGetLastError();
  return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS;
#else
  return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS || errno == EINTR;
#endif
}

bool prepare_socket(SOCKET s) {
#ifdef _WIN32
  u_long nonblocking = 1;
  return ioctlsocket(s, FIONBIO, &nonblocking) == 0;
#else
  // So that the BBS, which wwivd starts, doesn't keep the connection open.
  fcntl(s, F_SETFD, FD_CLOEXEC);
  return fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK) != -1;
#endif
}

// A socket that failed is ready too.
bool wait_for(SOCKET s, bool write, std::chrono::milliseconds timeout) {
#ifndef _WIN32
  if (s >= FD_SETSIZE) {
    return false;
  }
#endif
  fd_set ready;
  fd_set failed;
  FD_ZERO(&ready);
  FD_ZERO(&failed);
  FD_SET(s, &ready);
  FD_SET(s, &failed);
  timeval tv{};
  tv.tv_sec = static_cast<decltype(tv.tv_sec)>(timeout.count() / 1000);
  tv.tv_usec = static_cast<decltype(tv.tv_usec)>(timeout.count() % 1000 * 1000);
  return select(static_cast<int>(s) + 1, write ? nullptr : &ready, write ? &ready : nullptr,
                &failed, &tv) > 0;
}

} // namespace

std::expected<IrcSocket, std::string> IrcSocket::connect(const std::string& server, int port) {
  if (!InitializeSockets()) {
    return std::unexpected("unable to initialize sockets");
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* addresses = nullptr;
  if (getaddrinfo(server.c_str(), std::to_string(port).c_str(), &hints, &addresses) != 0) {
    return std::unexpected(StrCat("unable to look up ", server));
  }
  auto free_addresses = finally([&addresses] { freeaddrinfo(addresses); });

  for (const auto* a = addresses; a != nullptr; a = a->ai_next) {
    SocketHandle sock(socket(a->ai_family, a->ai_socktype, a->ai_protocol));
    if (!sock || !prepare_socket(sock.get())) {
      continue;
    }
    if (::connect(sock.get(), a->ai_addr, static_cast<socklen_t>(a->ai_addrlen)) != 0 &&
        (!would_block() || !wait_for(sock.get(), true, IRC_SOCKET_TIMEOUT))) {
      continue;
    }
    int error = 0;
    socklen_t len = sizeof(error);
    if (getsockopt(sock.get(), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &len) == 0 &&
        error == 0) {
      return IrcSocket(std::move(sock));
    }
  }
  return std::unexpected("unable to connect");
}

std::expected<std::size_t, std::string> IrcSocket::receive(char* data, std::size_t size) {
  const auto n = ::recv(sock_.get(), data, static_cast<int>(size), 0);
  if (n > 0) {
    return static_cast<std::size_t>(n);
  }
  if (n == 0) {
    return std::unexpected("the server closed the connection");
  }
  if (would_block()) {
    return std::size_t{0};
  }
  return std::unexpected("the connection was lost");
}

std::expected<std::size_t, std::string> IrcSocket::send(const char* data, std::size_t size) {
  const auto n = ::send(sock_.get(), data, static_cast<int>(size), MSG_NOSIGNAL);
  if (n > 0) {
    return static_cast<std::size_t>(n);
  }
  if (n == 0 || would_block()) {
    return std::size_t{0};
  }
  return std::unexpected("the connection was lost");
}

bool IrcSocket::wait_readable(std::chrono::milliseconds timeout) const {
  return wait_for(sock_.get(), false, timeout);
}

bool IrcSocket::wait_writable(std::chrono::milliseconds timeout) const {
  return wait_for(sock_.get(), true, timeout);
}

} // namespace wwiv::wwivd
