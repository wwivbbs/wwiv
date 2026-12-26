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

#include "core/log.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "wwivd/irc_socket.h"
#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/sha256.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

using namespace wwiv::strings;

namespace wwiv::wwivd {

namespace {

std::string tls_error(int status) {
  char message[256];
  mbedtls_strerror(status, message, sizeof(message));
  return fmt::format("{} (mbedTLS status -0x{:x})", message, -status);
}

std::string fingerprint(const mbedtls_x509_crt& cert) {
  unsigned char hash[32];
  if (mbedtls_sha256(cert.raw.p, cert.raw.len, hash, 0) != 0) {
    return {};
  }
  std::string out;
  for (const auto b : hash) {
    out += fmt::format("{:02x}", b);
  }
  return out;
}

// What mbedTLS found wrong with a certificate, on one line.
std::string verify_errors(uint32_t flags) {
  char buf[1024];
  const auto len = mbedtls_x509_crt_verify_info(buf, sizeof(buf), "", flags);
  if (len <= 0) {
    return "it couldn't be checked";
  }
  std::string s(buf, static_cast<std::size_t>(len));
  StringTrim(&s);
  StringReplace(&s, "\n", "; ");
  return s;
}

// mbedTLS keeps pointers between these, so this doesn't move once it's set up.
class TlsConnection final : public IrcConnection {
public:
  explicit TlsConnection(IrcSocket sock) : sock_(std::move(sock)) {
    mbedtls_ssl_init(&ssl_);
    mbedtls_ssl_config_init(&conf_);
    mbedtls_x509_crt_init(&authorities_);
    mbedtls_entropy_init(&entropy_);
    mbedtls_ctr_drbg_init(&random_);
  }

  ~TlsConnection() override {
    if (connected_) {
      // It's only polite, so don't wait until there's room for it.
      mbedtls_ssl_close_notify(&ssl_);
    }
    mbedtls_ssl_free(&ssl_);
    mbedtls_ssl_config_free(&conf_);
    mbedtls_x509_crt_free(&authorities_);
    mbedtls_ctr_drbg_free(&random_);
    mbedtls_entropy_free(&entropy_);
  }

  TlsConnection(const TlsConnection&) = delete;
  TlsConnection& operator=(const TlsConnection&) = delete;

  // Returns why it failed, or an empty string if it didn't.
  std::string connect(const sdk::irc_bridge_config_t& config) {
    if (const auto status = set_up(config); status != 0) {
      return StrCat("unable to set up TLS: ", tls_error(status));
    }
    if (const auto status = handshake(); status != 0) {
      return StrCat("unable to connect with TLS: ", tls_error(status));
    }
    if (auto why = check_cert(config); !why.empty()) {
      return why;
    }
    connected_ = true;
    VLOG(1) << "IRC: connected with " << mbedtls_ssl_get_version(&ssl_) << ", "
            << mbedtls_ssl_get_ciphersuite(&ssl_);
    return {};
  }

  std::expected<std::string, std::string> receive() override {
    unsigned char buf[4096];
    const auto n = mbedtls_ssl_read(&ssl_, buf, sizeof(buf));
    if (n > 0) {
      return std::string(reinterpret_cast<const char*>(buf), static_cast<std::size_t>(n));
    }
    if (is_busy(n)) {
      return std::string{};
    }
    if (n == 0 || n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || n == MBEDTLS_ERR_SSL_CONN_EOF) {
      return std::unexpected("the server closed the connection");
    }
    return std::unexpected(StrCat("the connection was lost: ", tls_error(n)));
  }

  bool send(const std::string& data) override {
    std::size_t sent = 0;
    while (sent < data.size()) {
      // After a partial write this has to be called again with the same data.
      const auto n =
          mbedtls_ssl_write(&ssl_, reinterpret_cast<const unsigned char*>(data.data()) + sent,
                            data.size() - sent);
      if (n > 0) {
        sent += static_cast<std::size_t>(n);
      } else if (!is_busy(n) || !wait(n, IRC_SOCKET_TIMEOUT)) {
        return false;
      }
    }
    return true;
  }

private:
  // Is there only nothing to do right now?
  static bool is_busy(int status) {
    return status == MBEDTLS_ERR_SSL_WANT_READ || status == MBEDTLS_ERR_SSL_WANT_WRITE ||
           status == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET;
  }

  // Waits for what status says is needed to go on.
  [[nodiscard]] bool wait(int status, std::chrono::milliseconds timeout) const {
    switch (status) {
    case MBEDTLS_ERR_SSL_WANT_READ:
      return sock_.wait_readable(timeout);
    case MBEDTLS_ERR_SSL_WANT_WRITE:
      return sock_.wait_writable(timeout);
    default:
      return true;
    }
  }

  static int send_bytes(void* self, const unsigned char* data, std::size_t size) {
    const auto n =
        static_cast<TlsConnection*>(self)->sock_.send(reinterpret_cast<const char*>(data), size);
    if (!n) {
      return MBEDTLS_ERR_NET_SEND_FAILED;
    }
    return *n == 0 ? MBEDTLS_ERR_SSL_WANT_WRITE : static_cast<int>(*n);
  }

  static int receive_bytes(void* self, unsigned char* data, std::size_t size) {
    const auto n =
        static_cast<TlsConnection*>(self)->sock_.receive(reinterpret_cast<char*>(data), size);
    if (!n) {
      return MBEDTLS_ERR_SSL_CONN_EOF;
    }
    return *n == 0 ? MBEDTLS_ERR_SSL_WANT_READ : static_cast<int>(*n);
  }

  int set_up(const sdk::irc_bridge_config_t& config) {
    // For TLS 1.3. It does nothing after the first time.
    if (psa_crypto_init() != PSA_SUCCESS) {
      return MBEDTLS_ERR_SSL_HW_ACCEL_FAILED;
    }
    if (const auto status = mbedtls_ctr_drbg_seed(&random_, mbedtls_entropy_func, &entropy_,
                                                  nullptr, 0);
        status != 0) {
      return status;
    }
    if (const auto status =
            mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_CLIENT,
                                        MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
        status != 0) {
      return status;
    }
    mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &random_);
    auto count = 0;
    for (const auto& cert : load_trusted_certs(config.ca_file)) {
      // The size of a PEM certificate includes the null at the end.
      const auto size = cert.size() + (cert.starts_with("-----BEGIN") ? 1 : 0);
      // Skips the ones it can't read.
      if (mbedtls_x509_crt_parse(&authorities_,
                                 reinterpret_cast<const unsigned char*>(cert.c_str()),
                                 size) == 0) {
        ++count;
      }
    }
    VLOG(1) << "IRC: trusting " << count << " certificate authorities";
    mbedtls_ssl_conf_ca_chain(&conf_, &authorities_, nullptr);
    // Checks the certificate, but leaves it to check_cert() to refuse it, which
    // needs the certificate for that.
    mbedtls_ssl_conf_authmode(&conf_, MBEDTLS_SSL_VERIFY_OPTIONAL);
    if (const auto status = mbedtls_ssl_setup(&ssl_, &conf_); status != 0) {
      return status;
    }
    mbedtls_ssl_set_bio(&ssl_, this, send_bytes, receive_bytes, nullptr);
    return mbedtls_ssl_set_hostname(&ssl_, config.server.c_str());
  }

  int handshake() {
    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + IRC_SOCKET_TIMEOUT;
    for (;;) {
      const auto status = mbedtls_ssl_handshake(&ssl_);
      if (!is_busy(status)) {
        return status;
      }
      const auto left =
          std::chrono::duration_cast<std::chrono::milliseconds>(deadline - clock::now());
      if (left.count() <= 0 || !wait(status, left)) {
        return MBEDTLS_ERR_SSL_TIMEOUT;
      }
    }
  }

  // Returns why the server's certificate isn't trusted, or an empty string if it is.
  [[nodiscard]] std::string check_trust(const sdk::irc_bridge_config_t& config) const {
#ifdef _WIN32
    if (config.ca_file.empty()) {
      std::vector<std::string> certs;
      for (const auto* c = mbedtls_ssl_get_peer_cert(&ssl_); c != nullptr; c = c->next) {
        certs.emplace_back(reinterpret_cast<const char*>(c->raw.p), c->raw.len);
      }
      return check_cert_with_windows(certs, config.server);
    }
#else
    (void)config;
#endif
    const auto flags = mbedtls_ssl_get_verify_result(&ssl_);
    return flags != 0 ? verify_errors(flags) : std::string{};
  }

  // Returns why the server's certificate isn't accepted, or an empty string if it is.
  [[nodiscard]] std::string check_cert(const sdk::irc_bridge_config_t& config) const {
    const auto* cert = mbedtls_ssl_get_peer_cert(&ssl_);
    if (cert == nullptr) {
      return "the server didn't send a certificate";
    }
    const auto print = fingerprint(*cert);
    std::string why;
    if (!config.cert_fingerprint.empty()) {
      // It's this certificate or none, so nothing else about it matters.
      if (print == config.cert_fingerprint) {
        return {};
      }
      why = "the server's certificate isn't the one in CERT_FINGERPRINT";
    } else if (const auto problem = check_trust(config); !problem.empty()) {
      why = StrCat("the server's certificate isn't trusted: ", problem);
    } else {
      return {};
    }
    return StrCat(why, ". If you know that this is your server's certificate, set ",
                  "CERT_FINGERPRINT = ", print, " in the [IRC] section of chat.ini");
  }

  IrcSocket sock_;
  mbedtls_ssl_context ssl_;
  mbedtls_ssl_config conf_;
  mbedtls_x509_crt authorities_;
  mbedtls_entropy_context entropy_;
  mbedtls_ctr_drbg_context random_;
  bool connected_{false};
};

} // namespace

irc_connect_result_t connect_irc_tls(const sdk::irc_bridge_config_t& config,
                                     const std::stop_token& st) {
  auto sock = IrcSocket::connect(config.server, config.port, st);
  if (!sock) {
    return std::unexpected(sock.error());
  }
  auto connection = std::make_unique<TlsConnection>(std::move(*sock));
  if (auto why = connection->connect(config); !why.empty()) {
    return std::unexpected(why);
  }
  return connection;
}

} // namespace wwiv::wwivd
