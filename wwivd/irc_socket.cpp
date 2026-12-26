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

#include "core/strings.h"
#include <cerrno>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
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

// How long it may take to notice that a stop is requested.
constexpr std::chrono::milliseconds STOP_INTERVAL{100};

// Returns what select does: 0 if it's not ready in time, and less if it can't
// wait. A socket that failed is ready too.
int wait_once(SOCKET s, bool write, std::chrono::milliseconds timeout) {
#ifndef _WIN32
  if (s >= FD_SETSIZE) {
    errno = EINVAL;
    return -1;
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
                &failed, &tv);
}

// Returns false if it's not ready in time, or a stop is requested.
bool wait_for(SOCKET s, bool write, std::chrono::milliseconds timeout, const std::stop_token& st) {
  using clock = std::chrono::steady_clock;
  const auto deadline = clock::now() + timeout;
  while (!st.stop_requested()) {
    const auto left =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - clock::now());
    if (left.count() <= 0) {
      return false;
    }
    const auto n = wait_once(s, write, left < STOP_INTERVAL ? left : STOP_INTERVAL);
    if (n > 0) {
      return true;
    }
    if (n < 0 && !would_block()) {
      return false;
    }
  }
  return false;
}

using addresses_t = std::shared_ptr<addrinfo>;

// Returns null if there are none, or a stop is requested.
addresses_t look_up(const std::string& server, int port, const std::stop_token& st) {
  std::promise<addresses_t> promise;
  auto result = promise.get_future();
  // This can take long and there's no way to interrupt it, so on a stop it's
  // left to finish by itself. It only uses what it owns.
  std::thread([server, port, promise = std::move(promise)]() mutable {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (getaddrinfo(server.c_str(), std::to_string(port).c_str(), &hints, &found) == 0 && found) {
      promise.set_value(addresses_t(found, [](addrinfo* a) { freeaddrinfo(a); }));
    } else {
      promise.set_value(nullptr);
    }
  }).detach();
  while (result.wait_for(STOP_INTERVAL) != std::future_status::ready) {
    if (st.stop_requested()) {
      return nullptr;
    }
  }
  return result.get();
}

} // namespace

std::expected<IrcSocket, std::string> IrcSocket::connect(const std::string& server, int port,
                                                         std::stop_token st) {
  if (!InitializeSockets()) {
    return std::unexpected("unable to initialize sockets");
  }
  const auto addresses = look_up(server, port, st);
  if (!addresses) {
    return std::unexpected(StrCat("unable to look up ", server));
  }

  for (const auto* a = addresses.get(); a != nullptr && !st.stop_requested(); a = a->ai_next) {
    SocketHandle sock(socket(a->ai_family, a->ai_socktype, a->ai_protocol));
    if (!sock || !prepare_socket(sock.get())) {
      continue;
    }
    if (::connect(sock.get(), a->ai_addr, static_cast<socklen_t>(a->ai_addrlen)) != 0 &&
        (!would_block() || !wait_for(sock.get(), true, IRC_SOCKET_TIMEOUT, st))) {
      continue;
    }
    int error = 0;
    socklen_t len = sizeof(error);
    if (getsockopt(sock.get(), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &len) == 0 &&
        error == 0) {
      return IrcSocket(std::move(sock), std::move(st));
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
  return wait_for(sock_.get(), false, timeout, st_);
}

bool IrcSocket::wait_writable(std::chrono::milliseconds timeout) const {
  return wait_for(sock_.get(), true, timeout, st_);
}

} // namespace wwiv::wwivd
