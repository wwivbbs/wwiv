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
#include "wwivd/irc_connection.h"

#include "core/net.h"
#include "core/scope_exit.h"
#include "core/strings.h"
#include "core/textfile.h"
#include <cerrno>
#include <chrono>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <WinSock2.h>
#include <WS2tcpip.h>
// After WinSock2.h.
#include <wincrypt.h>
#pragma comment(lib, "Crypt32.lib")
#else
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#endif

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::wwivd {

namespace {

constexpr auto TIMEOUT = 10s;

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

// Waits until s can be written to, which it also is once connecting failed.
bool wait_writable(SOCKET s, std::chrono::seconds timeout) {
#ifndef _WIN32
  if (s >= FD_SETSIZE) {
    return false;
  }
#endif
  fd_set write_set;
  fd_set error_set;
  FD_ZERO(&write_set);
  FD_ZERO(&error_set);
  FD_SET(s, &write_set);
  FD_SET(s, &error_set);
  timeval tv{};
  tv.tv_sec = static_cast<decltype(tv.tv_sec)>(timeout.count());
  return select(static_cast<int>(s) + 1, nullptr, &write_set, &error_set, &tv) > 0;
}

class PlainConnection final : public IrcConnection {
public:
  explicit PlainConnection(SocketHandle sock) : sock_(std::move(sock)) {}

  std::expected<std::string, std::string> receive() override {
    char buf[4096];
    const auto n = ::recv(sock_.get(), buf, sizeof(buf), 0);
    if (n > 0) {
      return std::string(buf, static_cast<std::size_t>(n));
    }
    if (n == 0) {
      return std::unexpected("the server closed the connection");
    }
    if (would_block()) {
      return std::string{};
    }
    return std::unexpected("the connection was lost");
  }

  bool send(const std::string& data) override {
    std::string_view rest{data};
    while (!rest.empty()) {
      const auto n = ::send(sock_.get(), rest.data(), static_cast<int>(rest.size()), MSG_NOSIGNAL);
      if (n > 0) {
        rest.remove_prefix(static_cast<std::size_t>(n));
      } else if (!would_block() || !wait_writable(sock_.get(), TIMEOUT)) {
        return false;
      }
    }
    return true;
  }

private:
  SocketHandle sock_;
};

} // namespace

irc_connect_result_t connect_irc_plain(const sdk::irc_bridge_config_t& config) {
  if (!InitializeSockets()) {
    return std::unexpected("unable to initialize sockets");
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* addresses = nullptr;
  if (getaddrinfo(config.server.c_str(), std::to_string(config.port).c_str(), &hints,
                  &addresses) != 0) {
    return std::unexpected(StrCat("unable to look up ", config.server));
  }
  auto free_addresses = finally([&addresses] { freeaddrinfo(addresses); });

  for (const auto* a = addresses; a != nullptr; a = a->ai_next) {
    SocketHandle sock(socket(a->ai_family, a->ai_socktype, a->ai_protocol));
    if (!sock || !prepare_socket(sock.get())) {
      continue;
    }
    if (connect(sock.get(), a->ai_addr, static_cast<socklen_t>(a->ai_addrlen)) != 0 &&
        (!would_block() || !wait_writable(sock.get(), TIMEOUT))) {
      continue;
    }
    int error = 0;
    socklen_t len = sizeof(error);
    if (getsockopt(sock.get(), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &len) == 0 &&
        error == 0) {
      return std::make_unique<PlainConnection>(std::move(sock));
    }
  }
  return std::unexpected("unable to connect");
}

irc_connect_result_t connect_irc(const sdk::irc_bridge_config_t& config) {
  if (!config.tls) {
    return connect_irc_plain(config);
  }
#ifdef WWIV_HAS_CRYPTLIB
  return connect_irc_tls(config);
#else
  return std::unexpected("this wwivd was built without cryptlib, so it can't use TLS");
#endif
}

static std::vector<std::string> read_pem_file(const std::string& path) {
  static constexpr std::string_view BEGIN = "-----BEGIN CERTIFICATE-----";
  static constexpr std::string_view END = "-----END CERTIFICATE-----";
  std::vector<std::string> out;
  TextFile file(path, "rt");
  if (!file) {
    return out;
  }
  const auto s = file.ReadFileIntoString();
  for (auto start = s.find(BEGIN); start != std::string::npos; start = s.find(BEGIN, start)) {
    const auto end = s.find(END, start);
    if (end == std::string::npos) {
      break;
    }
    out.push_back(StrCat(s.substr(start, end + END.size() - start), "\n"));
    start = end;
  }
  return out;
}

std::vector<std::string> load_trusted_certs(const std::string& ca_file) {
  if (!ca_file.empty()) {
    return read_pem_file(ca_file);
  }
#ifdef _WIN32
  std::vector<std::string> out;
  if (auto* const store = CertOpenSystemStoreW(0, L"ROOT")) {
    const CERT_CONTEXT* cert = nullptr;
    // Frees the one that it's passed.
    while ((cert = CertEnumCertificatesInStore(store, cert)) != nullptr) {
      out.emplace_back(reinterpret_cast<const char*>(cert->pbCertEncoded), cert->cbCertEncoded);
    }
    CertCloseStore(store, 0);
  }
  return out;
#else
  // Debian and Arch; Fedora and RHEL; openSUSE; Alpine, macOS and the BSDs.
  for (const auto* path :
       {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
        "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"}) {
    if (auto certs = read_pem_file(path); !certs.empty()) {
      return certs;
    }
  }
  return {};
#endif
}

} // namespace wwiv::wwivd
