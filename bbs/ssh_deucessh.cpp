/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2026, WWIV Software Services                */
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
// The parts of bbs/ssh.h that need an SSH library, using DeuceSSH
// (WWIV_SSH=deucessh). See also ssh_cryptlib.cpp and ssh_libssh.cpp.
#include "bbs/ssh_deucessh.h"

#include "bbs/ssh.h"

#ifdef _WIN32
#include <winsock2.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/select.h>
#include <sys/socket.h>
#endif // _WIN32

#include "core/log.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <deucessh-algorithms.h>
#include <deucessh-auth.h>
#include <deucessh-conn.h>
#include <deucessh.h>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace wwiv::bbs {

using namespace std::chrono_literals;
using std::chrono::steady_clock;

// The same file as with libssh, since each can read the other's.
const char* const Key::FILENAME = "wwiv_ssh.key";

// How long a client has to say that it speaks SSH. Scanner bots often connect
// and send nothing, and each one holds a BBS node until it is dropped.
static constexpr auto CLIENT_BANNER_TIMEOUT = 15s;

// How long a client has to log in, which includes a user typing a password.
static constexpr auto LOGIN_TIMEOUT = 120s;

// How long to wait for the last output to reach the caller when hanging up.
static constexpr auto CLOSE_TIMEOUT = 5s;

// How much output can wait inside DeuceSSH. By default it's 2 MB, all of which
// the caller would still have to read after aborting a long listing.
static constexpr uint32_t SEND_BUFFER_SIZE = 32 * 1024;

#ifdef _WIN32
static constexpr int SEND_FLAGS = 0;
static bool would_block() { return WSAGetLastError() == WSAEWOULDBLOCK; }
#else
#ifdef MSG_NOSIGNAL
static constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
static constexpr int SEND_FLAGS = 0;
#endif // MSG_NOSIGNAL
static bool would_block() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
#endif // _WIN32

DeuceSshSocket::DeuceSshSocket(SOCKET s, time_point first_line_deadline)
    : socket_(s), first_line_deadline_(first_line_deadline) {
#ifdef _WIN32
  u_long nonblocking = 1;
  ioctlsocket(s, FIONBIO, &nonblocking);
#else
  fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
#endif // _WIN32
}

void DeuceSshSocket::Attach(dssh_session session) {
  dssh_session_set_cbdata(session, this, this, this, this);
}

// Waits a short time for the socket. Returns 0 if it's worth trying again.
int DeuceSshSocket::Wait(dssh_session session, bool for_write) const {
  if (dssh_session_is_terminated(session)) {
    return DSSH_ERROR_TERMINATED;
  }
  const auto now = steady_clock::now();
  if (now >= deadline_.load() || (!heard_ && now >= first_line_deadline_)) {
    return DSSH_ERROR_TIMEOUT;
  }
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(socket_, &fds);
  timeval tv{0, 100000};
  select(static_cast<int>(socket_) + 1, for_write ? nullptr : &fds, for_write ? &fds : nullptr,
         nullptr, &tv);
  return 0;
}

int DeuceSshSocket::Read(uint8_t* buf, size_t size, dssh_session session) {
  while (size > 0) {
    // Not only in Wait, which a caller who never stops sending wouldn't reach.
    if (steady_clock::now() >= deadline_.load()) {
      return DSSH_ERROR_TIMEOUT;
    }
    const int n = recv(socket_, reinterpret_cast<char*>(buf), static_cast<int>(size), 0);
    if (n > 0) {
      heard_ = heard_ || memchr(buf, '\n', n) != nullptr;
      buf += n;
      size -= n;
    } else if (n == 0 || !would_block()) {
      return DSSH_ERROR_TERMINATED;
    } else if (const int rc = Wait(session, false); rc != 0) {
      return rc;
    }
  }
  return 0;
}

int DeuceSshSocket::Write(const uint8_t* buf, size_t size, dssh_session session) {
  while (size > 0) {
    const int n =
        send(socket_, reinterpret_cast<const char*>(buf), static_cast<int>(size), SEND_FLAGS);
    if (n > 0) {
      buf += n;
      size -= n;
    } else if (!would_block()) {
      return DSSH_ERROR_TERMINATED;
    } else if (const int rc = Wait(session, true); rc != 0) {
      return rc;
    }
  }
  return 0;
}

static int transport_read(uint8_t* buf, size_t size, dssh_session session, void* cbdata) {
  return static_cast<DeuceSshSocket*>(cbdata)->Read(buf, size, session);
}

static int transport_write(uint8_t* buf, size_t size, dssh_session session, void* cbdata) {
  return static_cast<DeuceSshSocket*>(cbdata)->Write(buf, size, session);
}

// Called for a line before the client's version. Only servers may send those, so
// this is something else, such as a web browser.
static int refuse_extra_line(uint8_t*, size_t, void*) { return DSSH_ERROR_INVALID; }

// DeuceSSH's settings and host keys belong to the process, and can't change
// once it has had a session.
static void deucessh_once_init() {
  static const bool ok = [] {
    // The order is the order of preference. AES-128-CBC, which DeuceSSH also
    // has, is left out, since it advises servers not to offer it.
    for (const auto register_algorithm : {
             dssh_register_mlkem768x25519_sha256,
             dssh_register_sntrup761x25519_sha512,
             dssh_register_curve25519_sha256,
             dssh_register_dh_gex_sha256,
             dssh_register_dh_group16_sha512,
             dssh_register_dh_group14_sha256,
             // Only RSA, since older terminal programs know nothing else.
             dssh_register_rsa_sha2_512,
             dssh_register_rsa_sha2_256,
             dssh_register_aead_aes_256_gcm,
             dssh_register_aes256_ctr,
             dssh_register_hmac_sha2_256,
             dssh_register_hmac_sha2_512,
             dssh_register_none_comp,
         }) {
      if (register_algorithm() != 0) {
        return false;
      }
    }
    return dssh_transport_set_callbacks(transport_write, transport_read, nullptr,
                                        refuse_extra_line) == 0;
  }();
  if (!ok) {
    LOG(ERROR) << "Unable to initialize DeuceSSH.";
  }
}

// DeuceSSH holds the key itself.
struct Key::Impl {};

Key::Key(const std::string& filename, const std::string& password)
    : filename_(filename), password_(password), impl_(std::make_unique<Impl>()) {
  deucessh_once_init();
}

Key::~Key() = default;

static int copy_passphrase(char* buf, int size, int, void* userdata) {
  const auto& password = *static_cast<const std::string*>(userdata);
  if (static_cast<int>(password.size()) > size) {
    return -1;
  }
  memcpy(buf, password.data(), password.size());
  return static_cast<int>(password.size());
}

bool Key::Open() {
  // rsa-sha2-256 and rsa-sha2-512 are two ways to sign with the same key.
  auto* password = const_cast<std::string*>(&password_);
  return dssh_rsa_sha2_512_load_key_file(filename_.c_str(), copy_passphrase, password) == 0 &&
         dssh_rsa_sha2_256_load_key_file(filename_.c_str(), copy_passphrase, password) == 0;
}

bool Key::Create() {
  // Without a callback the file isn't encrypted. Only we can read it either way.
  return dssh_rsa_sha2_512_generate_key(3072) == 0 &&
         dssh_rsa_sha2_512_save_key_file(filename_.c_str(),
                                         password_.empty() ? nullptr : copy_passphrase,
                                         const_cast<std::string*>(&password_)) == 0 &&
         Open();
}

struct SSHSession::Impl {
  explicit Impl(SOCKET s) : socket(s, steady_clock::now() + CLIENT_BANNER_TIMEOUT) {}
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  bool Login();

  DeuceSshSocket socket;
  dssh_session session{nullptr};
  dssh_channel channel{nullptr};
  // Held while reading from the channel. SSHSession::mu_ is for writing, and
  // close() takes both.
  std::mutex read_mu;
  std::string username;
  std::string password;
};

static dssh_log_action log_message(const dssh_log_record* record, void*) {
  std::string message(reinterpret_cast<const char*>(record->message), record->message_len);
  // Some of these are from the client.
  std::replace_if(
      message.begin(), message.end(), [](unsigned char c) { return c < 32 || c == 127; }, '?');
  LOG(INFO) << "SSH: " << message;
  return DSSH_LOG_LOCAL_ONLY;
}

static int auth_password(const uint8_t* user, size_t user_len, const uint8_t* password,
                         size_t password_len, dssh_bytes_result*, void* cbdata) {
  auto* impl = static_cast<SSHSession::Impl*>(cbdata);
  // The BBS checks these at its own logon, as it does for any other caller.
  impl->username.assign(reinterpret_cast<const char*>(user), user_len);
  impl->password.assign(reinterpret_cast<const char*>(password), password_len);
  return DSSH_AUTH_SUCCESS;
}

// One call, one channel. SyncTERM asks for a second one for SFTP.
static int open_channel(void* cbdata) {
  return static_cast<SSHSession::Impl*>(cbdata)->channel == nullptr ? 0 : DSSH_ERROR_REJECTED;
}

static int accept_shell(dssh_channel channel, const dssh_chan_params*, dssh_chan_accept_result*,
                        void*) {
  return dssh_chan_set_tx_buffer_size(channel, SEND_BUFFER_SIZE);
}

// Without this, DeuceSSH keeps events such as window size changes for us to
// read, and closes the channel once it has too many.
static void ignore_event(dssh_channel, const dssh_chan_event*, void*) {}

// Handles requests from the client until it has given a password and asked for
// a shell.
bool SSHSession::Impl::Login() {
  socket.set_deadline(steady_clock::now() + LOGIN_TIMEOUT);
  session = dssh_session_init(false, 0);
  if (session == nullptr) {
    LOG(ERROR) << "Unable to start an SSH session.";
    return false;
  }
  socket.Attach(session);
  dssh_session_set_log_cb(session, log_message, nullptr);
  dssh_session_set_event_cb(session, ignore_event, nullptr);
  dssh_session_set_channel_open_cb(session, open_channel, this);

  dssh_auth_server_cbs auth{};
  auth.methods_str = "password";
  auth.password_cb = auth_password;
  auth.cbdata = this;
  dssh_chan_accept_cbs accept{};
  accept.shell = accept_shell;
  // The last one has no timeout, since the socket's deadline ends the session.
  int rc = dssh_transport_handshake(session);
  if (rc == 0) {
    rc = dssh_auth_server(session, &auth, nullptr, nullptr);
  }
  if (rc == 0) {
    rc = dssh_session_start(session);
  }
  if (rc == 0) {
    rc = dssh_chan_accept_ex(session, &accept, -1, &channel);
  }
  if (rc != 0) {
    LOG(ERROR) << "SSH login failed: " << dssh_strerror(rc);
    return false;
  }
  socket.set_deadline(DeuceSshSocket::time_point::max());
  return true;
}

SSHSession::SSHSession(int socket_handle, const Key&)
    : impl_(std::make_unique<Impl>(static_cast<SOCKET>(socket_handle))),
      socket_handle_(socket_handle) {
  if (!impl_->Login()) {
    close();
    return;
  }
  VLOG(1) << "SSH session started; cipher: "
          << dssh_transport_get_enc_name(impl_->session, DSSH_SERVER_TO_CLIENT);
  remote_username_ = std::move(impl_->username);
  remote_password_ = std::move(impl_->password);
  initialized_ = true;
}

SSHSession::~SSHSession() { close(); }

int SSHSession::PushData(const char* data, size_t size) {
  size_t sent = 0;
  while (sent < size) {
    std::lock_guard<std::mutex> lock(mu_);
    if (closed_.load()) {
      break;
    }
    const auto rc = dssh_chan_write(impl_->channel, 0,
                                    reinterpret_cast<const uint8_t*>(data + sent), size - sent);
    if (rc > 0) {
      sent += static_cast<size_t>(rc);
      continue;
    }
    if (rc != DSSH_ERROR_NOMORE) {
      LOG(INFO) << "SSH write failed: " << dssh_strerror(static_cast<int>(rc));
      break;
    }
    // The client isn't keeping up. Not for long, since close() needs the lock.
    dssh_chan_poll(impl_->channel, DSSH_POLL_WRITE, 50);
  }
  return static_cast<int>(sent);
}

int SSHSession::PopData(char* data, size_t buffer_size) {
  std::lock_guard<std::mutex> lock(impl_->read_mu);
  if (closed_.load()) {
    return -1;
  }
  const auto rc = dssh_chan_read(impl_->channel, 0, reinterpret_cast<uint8_t*>(data), buffer_size);
  if (rc > 0) {
    return static_cast<int>(rc);
  }
  if (rc == DSSH_ERROR_NOMORE) {
    return 0;
  }
  LOG(INFO) << "SSH read ended: "
            << (rc == 0 ? "the caller hung up" : dssh_strerror(static_cast<int>(rc)));
  return -1;
}

// DeuceSSH reads the socket on its own thread, so wait here for what it has
// read, and not at all on the socket.
bool SSHSession::has_pending_data() {
  std::lock_guard<std::mutex> lock(impl_->read_mu);
  if (closed_.load()) {
    return true;
  }
  // This only refuses any more channels, see open_channel.
  dssh_channel none = nullptr;
  const dssh_chan_accept_cbs accept{};
  dssh_chan_accept_ex(impl_->session, &accept, 0, &none);
  return dssh_chan_poll(impl_->channel, DSSH_POLL_READ, 50) != 0;
}

std::chrono::milliseconds SSHSession::max_read_wait() const { return 0ms; }

bool SSHSession::close() {
  // Both before taking the locks, so that the other threads give them up.
  if (closed_.exchange(true)) {
    return false;
  }
  impl_->socket.set_deadline(steady_clock::now() + CLOSE_TIMEOUT);
  std::scoped_lock lock(mu_, impl_->read_mu);
  if (impl_->session == nullptr) {
    return true;
  }
  if (impl_->channel != nullptr) {
    dssh_chan_close(impl_->channel, 0);
    impl_->channel = nullptr;
  }
  dssh_transport_disconnect(impl_->session, DSSH_DISCONNECT_BY_APPLICATION, "Bye");
  dssh_session_cleanup(impl_->session);
  impl_->session = nullptr;
#ifdef _WIN32
  shutdown(static_cast<SOCKET>(socket_handle_), SD_SEND);
#else
  shutdown(socket_handle_, SHUT_WR);
#endif // _WIN32
  return true;
}

} // namespace wwiv::bbs
