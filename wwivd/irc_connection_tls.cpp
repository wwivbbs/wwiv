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

#ifdef _WIN32
#define NOCRYPT /* Disable include of wincrypt.h */
#include <WinSock2.h>
#endif

#include "core/log.h"
#include "core/strings.h"
#include "cryptlib.h"
#include "fmt/format.h"
#include <chrono>
#include <expected>
#include <memory>
#include <set>
#include <string>
#include <utility>

using namespace wwiv::strings;

namespace wwiv::wwivd {

namespace {

constexpr int TIMEOUT_SECONDS = 10;

std::string crypt_error(CRYPT_HANDLE h, int status) {
  char message[1024];
  int len = 0;
  if (cryptStatusOK(cryptGetAttributeString(h, CRYPT_ATTRIBUTE_ERRORMESSAGE, nullptr, &len)) &&
      len > 0 && len < static_cast<int>(sizeof(message)) &&
      cryptStatusOK(cryptGetAttributeString(h, CRYPT_ATTRIBUTE_ERRORMESSAGE, message, &len))) {
    return fmt::format("{} (cryptlib status {})", std::string(message, len), status);
  }
  return fmt::format("cryptlib status {}", status);
}

bool init_cryptlib() {
  static const int status = cryptInit();
  return cryptStatusOK(status);
}

// The subject or issuer of cert, or an empty string if it can't be read. This
// only has the parts that tell authorities apart. The build of cryptlib that we
// use can't return the whole name.
std::string cert_name(CRYPT_CERTIFICATE cert, CRYPT_ATTRIBUTE_TYPE which) {
  if (cryptStatusError(cryptSetAttribute(cert, CRYPT_ATTRIBUTE_CURRENT, which))) {
    return {};
  }
  std::string name;
  for (const auto part : {CRYPT_CERTINFO_ORGANIZATIONNAME, CRYPT_CERTINFO_ORGANIZATIONALUNITNAME,
                          CRYPT_CERTINFO_COMMONNAME}) {
    char buf[1024];
    int len = 0;
    if (cryptStatusOK(cryptGetAttributeString(cert, part, nullptr, &len)) && len > 0 &&
        len <= static_cast<int>(sizeof(buf)) &&
        cryptStatusOK(cryptGetAttributeString(cert, part, buf, &len))) {
      name += StrCat(name.empty() ? "" : ", ", std::string(buf, static_cast<std::size_t>(len)));
    }
  }
  return name;
}

// Tells cryptlib to trust the authorities that chain says it comes from, if
// they're ones to trust. Whether they really signed it is up to cryptCheckCert.
// cryptlib has room for 256 objects, and a trusted certificate takes two of them
// for good, so it can't be told about all of the system's authorities.
void trust_issuers(CRYPT_CERTIFICATE chain, const std::string& ca_file) {
  std::set<std::string> issuers;
  auto status = cryptSetAttribute(chain, CRYPT_CERTINFO_CURRENT_CERTIFICATE, CRYPT_CURSOR_FIRST);
  while (cryptStatusOK(status)) {
    if (auto name = cert_name(chain, CRYPT_CERTINFO_ISSUERNAME); !name.empty()) {
      issuers.insert(std::move(name));
    }
    status = cryptSetAttribute(chain, CRYPT_CERTINFO_CURRENT_CERTIFICATE, CRYPT_CURSOR_NEXT);
  }

  const auto authorities = load_trusted_certs(ca_file);
  for (const auto& data : authorities) {
    CRYPT_CERTIFICATE cert;
    if (cryptStatusError(cryptImportCert(data.data(), static_cast<int>(data.size()), CRYPT_UNUSED,
                                         &cert))) {
      continue;
    }
    if (const auto name = cert_name(cert, CRYPT_CERTINFO_SUBJECTNAME); issuers.contains(name)) {
      // Fails if it's trusted already.
      cryptSetAttribute(cert, CRYPT_CERTINFO_TRUSTED_IMPLICIT, 1);
      VLOG(1) << "IRC: the server's certificate names a trusted authority: " << name;
    }
    cryptDestroyCert(cert);
  }
  VLOG(1) << "IRC: looked through " << authorities.size() << " trusted authorities";
}

// When connecting again, cryptlib resumes the TLS session from last time if the
// server agrees. It has no option to turn that off, and no certificate to
// check then. Only the server from last time can resume it, so that's fine as
// long as the certificate was good then. This keeps track of that. wwivd has
// one server, and one thread that connects to it.
class ResumeCheck final {
public:
  using clock = std::chrono::steady_clock;

  // Why it's too soon to connect, or an empty string if it isn't.
  [[nodiscard]] std::string wait() const {
    if (clock::now() < wait_until_) {
      return "waiting for an old TLS session, whose certificate wasn't accepted, to expire. "
             "Restart wwivd to connect now";
    }
    return {};
  }

  void checked(bool good) {
    if (good) {
      verified_ = true;
    } else {
      rejected_ = true;
    }
  }

  // May the session that was just resumed be used?
  [[nodiscard]] bool resumed() {
    if (verified_ && !rejected_) {
      return true;
    }
    // It may be the rejected one. cryptlib forgets it an hour after it was
    // last tried, and then it's as if there never was one.
    verified_ = rejected_ = false;
    wait_until_ = clock::now() + std::chrono::minutes(61);
    return false;
  }

private:
  bool verified_{false};
  bool rejected_{false};
  clock::time_point wait_until_{};
};

ResumeCheck& resume_check() {
  static ResumeCheck check;
  return check;
}

std::string fingerprint(CRYPT_CERTIFICATE cert) {
  unsigned char hash[CRYPT_MAX_HASHSIZE];
  int len = 0;
  std::string out;
  if (cryptStatusOK(
          cryptGetAttributeString(cert, CRYPT_CERTINFO_FINGERPRINT_SHA2, hash, &len))) {
    for (auto i = 0; i < len; i++) {
      out += fmt::format("{:02x}", hash[i]);
    }
  }
  return out;
}

// cryptlib has checked that the certificate has the server's name, but not who
// issued it. Returns why it isn't trusted, or an empty string if it is.
std::string check_cert(CRYPT_SESSION session, const sdk::irc_bridge_config_t& config) {
  CRYPT_CERTIFICATE cert;
  if (const auto status = cryptGetAttribute(session, CRYPT_SESSINFO_RESPONSE, &cert);
      cryptStatusError(status)) {
    return StrCat("unable to get the server's certificate: ", crypt_error(session, status));
  }
  cryptSetAttribute(cert, CRYPT_CERTINFO_CURRENT_CERTIFICATE, CRYPT_CURSOR_FIRST);
  // First, since checking the chain may move to another certificate in it.
  const auto print = fingerprint(cert);
  int self_signed = 0;
  const auto self_signed_status =
      cryptGetAttribute(cert, CRYPT_CERTINFO_SELFSIGNED, &self_signed);

  std::string why;
  if (!config.cert_fingerprint.empty()) {
    if (print.empty() || print != config.cert_fingerprint) {
      why = "the server's certificate isn't the one in CERT_FINGERPRINT";
    }
  } else if (cryptStatusError(self_signed_status) || self_signed) {
    // cryptCheckCert accepts these, though anyone can make one.
    why = "the server's certificate is self-signed";
  } else {
    trust_issuers(cert, config.ca_file);
    cryptSetAttribute(cert, CRYPT_CERTINFO_CURRENT_CERTIFICATE, CRYPT_CURSOR_FIRST);
    if (const auto status = cryptCheckCert(cert, CRYPT_UNUSED); cryptStatusError(status)) {
      why = StrCat("the server's certificate isn't trusted: ", crypt_error(cert, status));
    }
  }
  cryptDestroyCert(cert);
  if (why.empty()) {
    return {};
  }
  return StrCat(why, ". If you know that this is your server's certificate, set CERT_FINGERPRINT = ",
                print, " in the [IRC] section of chat.ini");
}

class TlsConnection final : public IrcConnection {
public:
  explicit TlsConnection(CRYPT_SESSION session) : session_(session) {}
  ~TlsConnection() override { cryptDestroySession(session_); }
  TlsConnection(const TlsConnection&) = delete;
  TlsConnection& operator=(const TlsConnection&) = delete;

  std::expected<std::string, std::string> receive() override {
    char buf[4096];
    int len = 0;
    const auto status = cryptPopData(session_, buf, sizeof(buf), &len);
    if (len > 0) {
      return std::string(buf, static_cast<std::size_t>(len));
    }
    // A timeout only means that nothing has arrived. If the connection is
    // dead, the pings that IrcSession sends will tell.
    if (cryptStatusOK(status) || status == CRYPT_ERROR_TIMEOUT) {
      return std::string{};
    }
    return std::unexpected(StrCat("the connection was closed: ", crypt_error(session_, status)));
  }

  bool send(const std::string& data) override {
    std::size_t sent = 0;
    while (sent < data.size()) {
      int len = 0;
      const auto status = cryptPushData(session_, data.data() + sent,
                                        static_cast<int>(data.size() - sent), &len);
      if (cryptStatusError(status) || len <= 0) {
        return false;
      }
      sent += static_cast<std::size_t>(len);
    }
    return cryptStatusOK(cryptFlushData(session_));
  }

private:
  const CRYPT_SESSION session_;
};

} // namespace

irc_connect_result_t connect_irc_tls(const sdk::irc_bridge_config_t& config) {
  if (!init_cryptlib()) {
    return std::unexpected("unable to initialize cryptlib");
  }
  if (const auto why = resume_check().wait(); !why.empty()) {
    return std::unexpected(why);
  }

  CRYPT_SESSION session;
  if (const auto status = cryptCreateSession(&session, CRYPT_UNUSED, CRYPT_SESSION_TLS);
      cryptStatusError(status)) {
    return std::unexpected(fmt::format("unable to create a TLS session ({})", status));
  }
  auto connection = std::make_unique<TlsConnection>(session);

  // cryptlib makes the connection itself, since it can't be given both a socket
  // and the name to check the certificate for.
  auto status = cryptSetAttributeString(session, CRYPT_SESSINFO_SERVER_NAME, config.server.data(),
                                        static_cast<int>(config.server.size()));
  if (cryptStatusOK(status)) {
    status = cryptSetAttribute(session, CRYPT_SESSINFO_SERVER_PORT, config.port);
  }
  if (cryptStatusOK(status)) {
    status = cryptSetAttribute(session, CRYPT_OPTION_NET_CONNECTTIMEOUT, TIMEOUT_SECONDS);
  }
  if (cryptStatusOK(status)) {
    status = cryptSetAttribute(session, CRYPT_OPTION_NET_READTIMEOUT, TIMEOUT_SECONDS);
  }
  if (cryptStatusOK(status)) {
    status = cryptSetAttribute(session, CRYPT_OPTION_NET_WRITETIMEOUT, TIMEOUT_SECONDS);
  }
  if (cryptStatusOK(status)) {
    // With CERT_FINGERPRINT it's that certificate or none, so the name in it
    // doesn't matter.
    const auto name_check =
        config.cert_fingerprint.empty() ? 0 : CRYPT_TLSOPTION_DISABLE_NAMEVERIFY;
    status = cryptSetAttribute(session, CRYPT_SESSINFO_TLS_OPTIONS,
                               CRYPT_TLSOPTION_MINVER_TLS12 | name_check);
  }
  if (cryptStatusOK(status)) {
    status = cryptSetAttribute(session, CRYPT_SESSINFO_ACTIVE, 1);
  }
  if (cryptStatusError(status)) {
    return std::unexpected(StrCat("unable to connect: ", crypt_error(session, status)));
  }
  int options = 0;
  if (cryptStatusError(status =
                           cryptGetAttribute(session, CRYPT_SESSINFO_TLS_OPTIONS, &options))) {
    return std::unexpected(StrCat("unable to get the options: ", crypt_error(session, status)));
  }
  if (options & CRYPT_TLSOPTION_RESUMED) {
    if (!resume_check().resumed()) {
      return std::unexpected("resumed a TLS session whose certificate wasn't accepted");
    }
  } else {
    const auto why = check_cert(session, config);
    resume_check().checked(why.empty());
    if (!why.empty()) {
      return std::unexpected(why);
    }
  }
  // From here on reads don't wait.
  if (cryptStatusError(status = cryptSetAttribute(session, CRYPT_OPTION_NET_READTIMEOUT, 0))) {
    return std::unexpected(StrCat("unable to set the timeout: ", crypt_error(session, status)));
  }
  return connection;
}

} // namespace wwiv::wwivd
