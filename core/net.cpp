/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                Copyright (C)2016-2022, WWIV Software Services          */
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
#include "core/net.h"

// Put these before the windows and os/2 includes. This was barfing on Win64
#include "core/ip_address.h"
#include "core/log.h"
#include "core/scope_exit.h"
#include "core/socket_exceptions.h"
#include "core/strings.h"
#include "core/wwivport.h"

#ifdef _WIN32

#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "Mswsock.lib")
#pragma comment(lib, "AdvApi32.lib")

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif 

#ifndef NOMINMAX
#define NOMINMAX
#endif 

#ifndef NOCRYPT
#define NOCRYPT // Disable include of wincrypt.h
#endif 

#include <winsock2.h>
#include <MSWSock.h>
#include <WS2tcpip.h>

#else

#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#endif // _WIN32

#ifdef __OS2__
#include <libcx/net.h>
#endif  // __OS2__

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

using namespace wwiv::strings;

namespace wwiv::core {

bool InitializeSockets() {
#ifdef _WIN32
  WSADATA wsadata;
  const auto result = WSAStartup(MAKEWORD(2, 2), &wsadata);
  if (result != 0) {
    LOG(ERROR) << "WSAStartup failed with error: " << result;
    return false;
  }
#endif // _WIN32
  return true;
}

/** The address in addr, with an IPv4-mapped IPv6 address as plain IPv4. */
static std::optional<std::string> AddressToString(const sockaddr_storage& addr) {
  char buf[INET6_ADDRSTRLEN]{};
  if (addr.ss_family == AF_INET) {
    const auto* a = reinterpret_cast<const sockaddr_in*>(&addr);
    if (!inet_ntop(AF_INET, &a->sin_addr, buf, sizeof(buf))) {
      return std::nullopt;
    }
    return buf;
  }
#ifndef __OS2__
  if (addr.ss_family == AF_INET6) {
    std::array<uint8_t, 16> bytes{};
    memcpy(bytes.data(), &reinterpret_cast<const sockaddr_in6*>(&addr)->sin6_addr, bytes.size());
    return ip_address(bytes).to_string();
  }
#endif // __OS2__
  return std::nullopt;
}

std::optional<std::string> GetRemotePeerAddress(SOCKET socket) {
  sockaddr_storage addr{};
  socklen_t size = sizeof(addr);
  if (getpeername(socket, reinterpret_cast<sockaddr*>(&addr), &size) == -1) {
    return std::nullopt;
  }
  return AddressToString(addr);
}

std::optional<std::string> GetRemotePeerHostname(SOCKET socket) {
  sockaddr_storage addr{};
  socklen_t size = sizeof(addr);

  char host[1024];
  char service[81];

  if (getpeername(socket, reinterpret_cast<sockaddr*>(&addr), &size) == -1) {
    return std::nullopt;
  }

  if (getnameinfo(reinterpret_cast<sockaddr*>(&addr), size, host, sizeof(host), service,
                  sizeof(service), 0) != 0) {
    return std::nullopt;
  }

  return std::string(host);
}

#if defined(__unix__)
static void SetCloseOnExec(SOCKET sock) {
  if (const auto flags = fcntl(sock, F_GETFD); flags != -1) {
    fcntl(sock, F_SETFD, flags | FD_CLOEXEC);
  }
}
#endif

SOCKET CreateListenSocket(int port, ip_version_t ip_version) {
#ifdef __OS2__
  if (ip_version == ip_version_t::v6) {
    throw socket_error("There is no IPv6 on OS/2");
  }
  const auto family = AF_INET;
#else
  const auto family = ip_version == ip_version_t::v6 ? AF_INET6 : AF_INET;
#endif // __OS2__

  // Closes it if one of the steps below throws.
  SocketHandle handle(socket(family, SOCK_STREAM, 0));
  if (!handle) {
    throw socket_error("Unable to create socket [socket]");
  }
  const auto sock = handle.get();
  int optval = 1;
  if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&optval),
                 sizeof(optval)) == -1) {
    throw socket_error("Unable to create socket [SO_REUSEADDR]");
  }
  if (setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<char*>(&optval),
                 sizeof(optval)) == -1) {
    throw socket_error("Unable to create socket [SO_KEEPALIVE]");
  }
  // Try to set nodelay.
  setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&optval), sizeof(optval));

  // The address is left zero, which is every one.
  sockaddr_storage my_addr{};
  socklen_t my_addr_size;
#ifndef __OS2__
  if (ip_version == ip_version_t::v6) {
    // Otherwise it would take the port for IPv4 as well on some systems.
    if (setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<char*>(&optval),
                   sizeof(optval)) == -1) {
      throw socket_error("Unable to create socket [IPV6_V6ONLY]");
    }
    auto* a = reinterpret_cast<sockaddr_in6*>(&my_addr);
    a->sin6_family = AF_INET6;
    a->sin6_port = htons(static_cast<uint16_t>(port));
    my_addr_size = sizeof(sockaddr_in6);
  } else
#endif // __OS2__
  {
    auto* a = reinterpret_cast<sockaddr_in*>(&my_addr);
    a->sin_family = AF_INET;
    a->sin_port = htons(static_cast<uint16_t>(port));
    my_addr_size = sizeof(sockaddr_in);
  }

#if defined(__unix__)
  // Listening sockets must never be inherited by the BBS or other children.
  SetCloseOnExec(sock);
#endif

  if (bind(sock, reinterpret_cast<sockaddr*>(&my_addr), my_addr_size) == -1) {
    const auto msg =
        StrCat("Error binding to socket, make sure nothing else is listening on port: ", port,
               "; errno: ", errno);
    throw socket_error(msg);
  }
  if (listen(sock, 10) == -1) {
    throw socket_error(StrCat("Error listening. errno: ", errno));
  }

  return handle.release();
}

bool is_rfc1918_private_address(const std::string& ip) {
  // RFC 1918 defined private address space:
  // 10.0.0.0/8 IP addresses: 10.0.0.0 - 10.255.255.255
  // 172.16.0.0/12 IP addresses: 172.16.0.0 - 172.31.255.255
  // 192.168.0.0/16 IP addresses: 192.168.0.0 - 192.168.255.255
  auto parts = SplitString(ip, ".");
  if (parts.size() != 4) {
    return false;
  }
  
  std::vector<int> o;
  o.reserve(4);
  for (const auto& part : parts) {
    const auto num = to_number<int>(part);
    // Validate octet is in valid range (0-255)
    if (num < 0 || num > 255) {
      return false;
    }
    o.push_back(num);
  }
  
  if (o.size() != 4) {
    return false;
  }
  
  const auto octet0 = o.at(0);
  const auto octet1 = o.at(1);
  
  // 10.0.0.0/8 - first octet must be exactly 10
  if (octet0 == 10) {
    return true;
  }
  
  // 172.16.0.0/12 - first octet must be 172, second octet must be 16-31
  if (octet0 == 172 && octet1 >= 16 && octet1 <= 31) {
    return true;
  }
  
  // 192.168.0.0/16 - first octet must be 192, second octet must be 168
  if (octet0 == 192 && octet1 == 168) {
    return true;
  }
  return false;
}

bool is_private_address(const std::string& ip) {
  if (ip.find(':') == std::string::npos) {
    return is_rfc1918_private_address(ip);
  }
  const auto first = std::strtoul(ip.c_str(), nullptr, 16);
  return (first & 0xfe00) == 0xfc00 || (first & 0xffc0) == 0xfe80;
}

/**
 * DBSRBL uses a special format for the IP addresses, so this function
 * maps the FQDN a.b.c.d to d.c.b.a.rbl_address so it may be used to
 * lookup against a DNSRBL.
 */
static std::string dns_rbl_name(const std::string& address, const std::string& rbl_address) {
  std::string out;
  auto v = SplitString(address, ".");
  for (auto it = v.rbegin(); it != v.rend(); ++it) {
    out.append(*it);
    out.push_back('.');
  }
  out.append(rbl_address);
  return out;
}

int get_dns_cc(const std::string& address, const std::string& rbl_address) {
  const auto s = dns_rbl_name(address, rbl_address);
  struct addrinfo* res = nullptr;
  const auto result = getaddrinfo(s.c_str(), nullptr, nullptr, &res);
  if (result != 0) {
    return 0;
  }

  auto at_exit = finally([res] { freeaddrinfo(res); });
  if (res->ai_family == AF_INET) {
    const auto ipv4 = reinterpret_cast<struct sockaddr_in*>(res->ai_addr);
    const uint32_t b = htonl(ipv4->sin_addr.s_addr) & 0x0000ffff;
    return b;
  }
  return 0;
}

void SocketHandle::reset(SOCKET sock) noexcept {
  if (sock_ != INVALID_SOCKET && sock_ != sock) {
    closesocket(sock_);
  }
  sock_ = sock;
}

/**
 * Accepts a connection on listen_sock. On POSIX systems the new socket is
 * close-on-exec so that it is not leaked into unrelated child processes;
 * whoever hands it to a child must pass it explicitly.
 */
static SOCKET AcceptClient(SOCKET listen_sock) {
  sockaddr_storage saddr{};
  socklen_t addr_size = sizeof(saddr);
#if defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__) ||  \
    defined(__DragonFly__)
  // Set close-on-exec atomically, so a child spawned by another thread
  // between accept and fcntl can't inherit this socket.
  return accept4(listen_sock, reinterpret_cast<sockaddr*>(&saddr), &addr_size, SOCK_CLOEXEC);
#else
  const auto s = accept(listen_sock, reinterpret_cast<sockaddr*>(&saddr), &addr_size);
#if defined(__unix__)
  if (s != INVALID_SOCKET) {
    SetCloseOnExec(s);
  }
#endif
  return s;
#endif
}

bool SetBlockingMode(SOCKET sock) {
  if (sock == INVALID_SOCKET) {
    return false;
  }

#ifdef _WIN32
  u_long nonblocking = 0;
  return ioctlsocket(sock, FIONBIO, &nonblocking) == NO_ERROR;
#else  // _WIN32
  const int flags = fcntl(sock, F_GETFL, 0 /* ignored */);
  if (flags == -1) {
    return false;
  }
  return fcntl(sock, F_SETFL, flags & ~O_NONBLOCK) != -1;
#endif // _WIN32
}

bool SendAll(SOCKET sock, const char* data, int size) {
  while (size > 0) {
    const auto n = send(sock, data, size, 0);
    if (n <= 0) {
      return false;
    }
    data += n;
    size -= static_cast<int>(n);
  }
  return true;
}

std::optional<std::vector<SOCKET>> WaitForInput(std::span<const SOCKET> socks,
                                                std::chrono::milliseconds timeout) {
  std::vector<SOCKET> ready;
#if defined(_WIN32) || defined(__OS2__)
  // An fd_set here is a list of sockets, so only their number is limited.
  if (socks.size() > FD_SETSIZE) {
    LOG(ERROR) << "WaitForInput: too many sockets: " << socks.size();
    return std::nullopt;
  }
  fd_set fds;
  FD_ZERO(&fds);
  SOCKET max_fd = 0;
  for (const auto sock : socks) {
    FD_SET(sock, &fds);
    if (sock > max_fd) {
      max_fd = sock;
    }
  }
  timeval tv{};
  tv.tv_sec = static_cast<long>(timeout.count() / 1000);
  tv.tv_usec = static_cast<long>((timeout.count() % 1000) * 1000);
  const auto status = select(static_cast<int>(max_fd) + 1, &fds, nullptr, nullptr,
                             timeout.count() < 0 ? nullptr : &tv);
  if (status < 0) {
#ifdef _WIN32
    LOG(ERROR) << "Error calling select; error: " << WSAGetLastError();
#else
    if (errno == EINTR) {
      return ready;
    }
    LOG(ERROR) << "Error calling select; errno: " << errno;
#endif
    return std::nullopt;
  }
  for (const auto sock : socks) {
    if (status > 0 && FD_ISSET(sock, &fds)) {
      ready.push_back(sock);
    }
  }
#else
  // Not select: an fd of FD_SETSIZE (1024) or more doesn't fit in an fd_set.
  std::vector<pollfd> fds;
  fds.reserve(socks.size());
  for (const auto sock : socks) {
    fds.push_back({sock, POLLIN, 0});
  }
  const auto status = poll(fds.data(), static_cast<nfds_t>(fds.size()),
                           timeout.count() < 0 ? -1 : static_cast<int>(timeout.count()));
  if (status < 0) {
    if (errno == EINTR) {
      return ready;
    }
    LOG(ERROR) << "Error calling poll; errno: " << errno;
    return std::nullopt;
  }
  for (const auto& fd : fds) {
    if (fd.revents & POLLNVAL) {
      LOG(ERROR) << "WaitForInput: not an open socket: " << fd.fd;
      return std::nullopt;
    }
    if (fd.revents != 0) {
      ready.push_back(fd.fd);
    }
  }
#endif
  return ready;
}

SocketSet::SocketSet()
  : SocketSet(2) {
};

SocketSet::SocketSet(int timeout_seconds)
  : SocketSet(std::chrono::seconds(timeout_seconds)) {
};

SocketSet::SocketSet(std::chrono::milliseconds timeout)
  : timeout_(timeout) {
};

SocketSet::~SocketSet() { close(); }

void SocketSet::close() {
  for (const auto& [sock, fn] : socket_fn_map_) {
    closesocket(sock);
  }
  socket_fn_map_.clear();
  socket_port_map_.clear();
}

void SocketSet::add_socket(SOCKET sock, int port, const socketset_accept_fn& fn) {
  socket_fn_map_.emplace(sock, fn);
  socket_port_map_.emplace(sock, port);
}

bool SocketSet::add(int port, const socketset_accept_fn& fn, const std::string& description,
                    bool ipv6) {
  auto s = CreateListenSocket(port);
  if (s == INVALID_SOCKET) {
    return false;
  }
  LOG(INFO) << "Listening to " << description << " on port: " << port;
  add_socket(s, port, fn);
  if (ipv6) {
    try {
      add_socket(CreateListenSocket(port, ip_version_t::v6), port, fn);
      LOG(INFO) << "Listening to " << description << " on port: " << port << " (IPv6)";
    } catch (const socket_error& e) {
      LOG(INFO) << "Not listening to " << description << " for IPv6: " << e.what();
    }
  }
  return true;
}

bool SocketSet::Run(std::atomic<bool>& exit_signal) {
  while (true) {
    if (exit_signal.load() == true) {
      return true;
    }
    if (!RunOnce()) {
      return false;
    }
  }
}

bool SocketSet::RunOnce() {
  std::vector<SOCKET> socks;
  socks.reserve(socket_fn_map_.size());
  for (const auto& [sock, fn] : socket_fn_map_) {
    socks.push_back(sock);
  }

  // A signal ends the wait early with nothing ready, so Run can check for the
  // exit signal.
  const auto ready =
      WaitForInput(socks, timeout_.count() > 0 ? timeout_ : std::chrono::milliseconds(-1));
  if (!ready) {
    return false;
  }
  for (const auto& e : socket_fn_map_) {
    if (std::ranges::contains(*ready, e.first)) {
      VLOG(4) << "Ready: " << e.first;
      const auto client_sock = AcceptClient(e.first);
      if (client_sock == INVALID_SOCKET) {
        LOG(ERROR) << "accept failed on port " << socket_port_map_.at(e.first)
                   << "; errno: " << errno;
        continue;
      }

#ifdef _WIN32
      auto newvalue = SO_SYNCHRONOUS_NONALERT;
      setsockopt(client_sock, SOL_SOCKET, SO_OPENTYPE, reinterpret_cast<char*>(&newvalue),
                 sizeof(newvalue));
#endif
      VLOG(4) << "Calling e.second";
      e.second({client_sock, socket_port_map_.at(e.first)});
    }
  }
  return true;
}

} // namespace wwiv
