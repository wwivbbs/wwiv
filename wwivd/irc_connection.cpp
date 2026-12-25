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

#include "core/strings.h"
#include "core/textfile.h"
#include "wwivd/irc_socket.h"
#include <memory>
#include <string>
#include <string_view>
#include <utility>

using namespace wwiv::strings;

namespace wwiv::wwivd {

namespace {

class PlainConnection final : public IrcConnection {
public:
  explicit PlainConnection(IrcSocket sock) : sock_(std::move(sock)) {}

  std::expected<std::string, std::string> receive() override {
    char buf[4096];
    const auto n = sock_.receive(buf, sizeof(buf));
    if (!n) {
      return std::unexpected(n.error());
    }
    return std::string(buf, *n);
  }

  bool send(const std::string& data) override {
    std::string_view rest{data};
    while (!rest.empty()) {
      const auto n = sock_.send(rest.data(), rest.size());
      if (!n || (*n == 0 && !sock_.wait_writable(IRC_SOCKET_TIMEOUT))) {
        return false;
      }
      rest.remove_prefix(*n);
    }
    return true;
  }

private:
  IrcSocket sock_;
};

} // namespace

irc_connect_result_t connect_irc_plain(const sdk::irc_bridge_config_t& config,
                                       const std::stop_token& st) {
  auto sock = IrcSocket::connect(config.server, config.port, st);
  if (!sock) {
    return std::unexpected(sock.error());
  }
  return std::make_unique<PlainConnection>(std::move(*sock));
}

irc_connect_result_t connect_irc(const sdk::irc_bridge_config_t& config, const std::stop_token& st) {
  if (!config.tls) {
    return connect_irc_plain(config, st);
  }
#ifdef WWIVD_HAS_TLS
  return connect_irc_tls(config, st);
#else
  return std::unexpected("this wwivd was built without TLS");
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
  return {};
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
