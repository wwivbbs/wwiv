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
// The parts of bbs/ssh.h that need an SSH library, using libssh
// (WWIV_SSH=libssh). See also ssh_cryptlib.cpp.
#include "bbs/ssh.h"

#ifdef _WIN32
#include <winsock2.h>
#else
#include <fcntl.h>
#include <sys/select.h>
#include <sys/socket.h>
#endif // _WIN32

#include "core/log.h"
#include <chrono>
#include <filesystem>
#include <libssh/callbacks.h>
#include <libssh/libssh.h>
#include <libssh/server.h>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

namespace wwiv::bbs {

using namespace std::chrono_literals;
using std::chrono::steady_clock;

const char* const Key::FILENAME = "wwiv_ssh.key";

// How long a client has to say that it speaks SSH. Scanner bots often connect
// and send nothing, and each one holds a BBS node until it is dropped.
static constexpr auto CLIENT_BANNER_TIMEOUT = 15s;

// How long a client has to log in, which includes a user typing a password.
static constexpr auto LOGIN_TIMEOUT = 120s;

// Added to the end of what libssh offers by default, for older terminal
// programs. The cryptlib build offers all of these too.
static constexpr char LEGACY_CIPHERS[] = "+aes256-cbc,aes128-cbc";
static constexpr char LEGACY_MACS[] = "+hmac-sha1";
static constexpr char LEGACY_KEX[] =
    "+diffie-hellman-group-exchange-sha1,diffie-hellman-group14-sha1";
// The host key is always RSA, since older terminal programs know nothing else.
static constexpr char HOST_KEY_ALGORITHMS[] = "rsa-sha2-512,rsa-sha2-256,ssh-rsa";

static void ssh_once_init() {
  static const int rc = ssh_init();
  if (rc != SSH_OK) {
    LOG(ERROR) << "Unable to initialize libssh.";
  }
}

struct Key::Impl {
  Impl() = default;
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  ~Impl() { ssh_key_free(key); }

  ssh_key key{nullptr};
};

Key::Key(const std::string& filename, const std::string& password)
    : filename_(filename), password_(password), impl_(std::make_unique<Impl>()) {
  ssh_once_init();
}

Key::~Key() = default;

bool Key::Open() {
  ssh_key_free(impl_->key);
  impl_->key = nullptr;
  // With a null passphrase, OpenSSL would ask for one on the BBS's console.
  return ssh_pki_import_privkey_file(filename_.c_str(), password_.c_str(), nullptr, nullptr,
                                     &impl_->key) == SSH_OK;
}

bool Key::Create() {
  ssh_key_free(impl_->key);
  impl_->key = nullptr;
  // A null context means RSA with libssh's default size, 3072 bits.
  if (ssh_pki_generate_key(SSH_KEYTYPE_RSA, nullptr, &impl_->key) != SSH_OK) {
    return false;
  }
  const char* passphrase = password_.empty() ? nullptr : password_.c_str();
  if (ssh_pki_export_privkey_file(impl_->key, passphrase, nullptr, nullptr, filename_.c_str()) !=
      SSH_OK) {
    return false;
  }
  std::error_code ec;
  std::filesystem::permissions(
      filename_, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
  if (ec) {
    LOG(WARNING) << "Unable to restrict access to " << filename_ << ": " << ec.message();
  }
  return true;
}

struct SSHSession::Impl {
  Impl() = default;
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  ~Impl() {
    // This also frees the channel.
    ssh_free(session);
    ssh_bind_free(bind);
  }

  bool Start(int socket_handle, const Key& key);
  bool KeyExchange(int socket_handle);
  bool Login();
  bool alive() const {
    return channel != nullptr && ssh_is_connected(session) && !ssh_channel_is_closed(channel);
  }

  ssh_bind bind{nullptr};
  ssh_session session{nullptr};
  ssh_channel channel{nullptr};
  // libssh keeps pointers to these.
  ssh_server_callbacks_struct server_callbacks{};
  ssh_channel_callbacks_struct channel_callbacks{};
  steady_clock::time_point started{steady_clock::now()};
  std::string username;
  std::string password;
  bool shell{false};
};

// libssh closes the socket it is given, but the rest of WWIV uses this one too,
// so give libssh its own handle to it.
static socket_t duplicate_socket(int socket_handle) {
#ifdef _WIN32
  WSAPROTOCOL_INFOW info{};
  if (WSADuplicateSocketW(static_cast<SOCKET>(socket_handle), GetCurrentProcessId(), &info) != 0) {
    return SSH_INVALID_SOCKET;
  }
  const auto s = WSASocketW(FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, &info, 0,
                            WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
  if (s != INVALID_SOCKET) {
    u_long nonblocking = 1;
    ioctlsocket(s, FIONBIO, &nonblocking);
  }
  return s;
#else
  const int s = fcntl(socket_handle, F_DUPFD_CLOEXEC, 0);
  if (s != -1) {
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
  }
  return s;
#endif // _WIN32
}

static int auth_password(ssh_session, const char* user, const char* password, void* userdata) {
  auto* impl = static_cast<SSHSession::Impl*>(userdata);
  // The BBS checks these at its own logon, as it does for any other caller.
  impl->username = user;
  impl->password = password;
  return SSH_AUTH_SUCCESS;
}

static ssh_channel open_channel(ssh_session session, void* userdata) {
  auto* impl = static_cast<SSHSession::Impl*>(userdata);
  if (impl->channel != nullptr) {
    // One call, one channel. SyncTERM asks for a second one for SFTP.
    return nullptr;
  }
  impl->channel = ssh_channel_new(session);
  if (impl->channel != nullptr) {
    ssh_set_channel_callbacks(impl->channel, &impl->channel_callbacks);
  }
  return impl->channel;
}

static int accept_pty(ssh_session, ssh_channel, const char*, int, int, int, int, void*) {
  return 0;
}

static int accept_shell(ssh_session, ssh_channel, void* userdata) {
  static_cast<SSHSession::Impl*>(userdata)->shell = true;
  return 0;
}

bool SSHSession::Impl::Start(int socket_handle, const Key& key) {
  bind = ssh_bind_new();
  session = ssh_new();
  if (bind == nullptr || session == nullptr) {
    return false;
  }
  // Don't let the system's libssh configuration change how the BBS works.
  const bool process_config = false;
  ssh_bind_options_set(bind, SSH_BIND_OPTIONS_PROCESS_CONFIG, &process_config);
  // The bind frees the key it is given.
  auto* host_key = ssh_key_dup(key.impl().key);
  if (ssh_bind_options_set(bind, SSH_BIND_OPTIONS_IMPORT_KEY, host_key) != SSH_OK) {
    LOG(ERROR) << "Unable to use the SSH host key: " << ssh_get_error(bind);
    ssh_key_free(host_key);
    return false;
  }
  for (const auto& [option, value] : {
           std::pair{SSH_BIND_OPTIONS_CIPHERS_C_S, LEGACY_CIPHERS},
           std::pair{SSH_BIND_OPTIONS_CIPHERS_S_C, LEGACY_CIPHERS},
           std::pair{SSH_BIND_OPTIONS_HMAC_C_S, LEGACY_MACS},
           std::pair{SSH_BIND_OPTIONS_HMAC_S_C, LEGACY_MACS},
           std::pair{SSH_BIND_OPTIONS_KEY_EXCHANGE, LEGACY_KEX},
           std::pair{SSH_BIND_OPTIONS_HOSTKEY_ALGORITHMS, HOST_KEY_ALGORITHMS},
       }) {
    if (ssh_bind_options_set(bind, option, value) != SSH_OK) {
      LOG(WARNING) << "Unable to offer " << value << " over SSH: " << ssh_get_error(bind);
    }
  }

  const auto s = duplicate_socket(socket_handle);
  if (s == SSH_INVALID_SOCKET) {
    LOG(ERROR) << "Unable to duplicate the SSH caller's socket.";
    return false;
  }
  if (ssh_bind_accept_fd(bind, session, s) != SSH_OK) {
    LOG(ERROR) << "Unable to start an SSH session: " << ssh_get_error(bind);
    return false;
  }
  ssh_set_blocking(session, 0);

  server_callbacks.userdata = this;
  server_callbacks.auth_password_function = auth_password;
  server_callbacks.channel_open_request_session_function = open_channel;
  ssh_callbacks_init(&server_callbacks);
  ssh_set_server_callbacks(session, &server_callbacks);
  channel_callbacks.userdata = this;
  channel_callbacks.channel_pty_request_function = accept_pty;
  channel_callbacks.channel_shell_request_function = accept_shell;
  ssh_callbacks_init(&channel_callbacks);

  // libssh refuses every other method, and tells the client to use this one.
  ssh_set_auth_methods(session, SSH_AUTH_METHOD_PASSWORD);
  return true;
}

bool SSHSession::Impl::KeyExchange(int socket_handle) {
  for (;;) {
    const int rc = ssh_handle_key_exchange(session);
    if (rc == SSH_OK) {
      return true;
    }
    if (rc != SSH_AGAIN) {
      LOG(ERROR) << "SSH handshake failed: " << ssh_get_error(session);
      return false;
    }
    const auto elapsed = steady_clock::now() - started;
    if (ssh_get_clientbanner(session) == nullptr && elapsed >= CLIENT_BANNER_TIMEOUT) {
      LOG(INFO) << "SSH client did not identify itself; closing the connection.";
      return false;
    }
    if (elapsed >= LOGIN_TIMEOUT) {
      LOG(INFO) << "SSH handshake timed out; closing the connection.";
      return false;
    }
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(socket_handle, &fds);
    timeval tv{0, 100000};
    select(socket_handle + 1, &fds, nullptr, nullptr, &tv);
  }
}

// Handles requests from the client until it has given a password and asked for
// a shell.
bool SSHSession::Impl::Login() {
  const std::unique_ptr<ssh_event_struct, decltype(&ssh_event_free)> event(ssh_event_new(),
                                                                           &ssh_event_free);
  if (!event || ssh_event_add_session(event.get(), session) != SSH_OK) {
    LOG(ERROR) << "Unable to wait for the SSH login.";
    return false;
  }
  while (!shell) {
    if (ssh_event_dopoll(event.get(), 100) == SSH_ERROR || !ssh_is_connected(session)) {
      LOG(ERROR) << "SSH login failed: " << ssh_get_error(session);
      break;
    }
    if (steady_clock::now() - started >= LOGIN_TIMEOUT) {
      LOG(INFO) << "SSH login timed out; closing the connection.";
      break;
    }
  }
  ssh_event_remove_session(event.get(), session);
  return shell;
}

SSHSession::SSHSession(int socket_handle, const Key& key)
    : impl_(std::make_unique<Impl>()), socket_handle_(socket_handle) {
  if (!impl_->Start(socket_handle, key) || !impl_->KeyExchange(socket_handle) || !impl_->Login()) {
    close();
    return;
  }
  VLOG(1) << "SSH session started; cipher: " << ssh_get_cipher_out(impl_->session);
  remote_username_ = std::move(impl_->username);
  remote_password_ = std::move(impl_->password);
  initialized_ = true;
}

SSHSession::~SSHSession() { close(); }

int SSHSession::PushData(const char* data, size_t size) {
  size_t sent = 0;
  for (;;) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (closed_.load() || !impl_->alive()) {
        break;
      }
      if (sent < size) {
        const int rc =
            ssh_channel_write(impl_->channel, data + sent, static_cast<uint32_t>(size - sent));
        if (rc < 0) {
          LOG(INFO) << "SSH write failed: " << ssh_get_error(impl_->session);
          break;
        }
        sent += rc;
      } else {
        // This is what makes libssh send the rest of what it has queued.
        ssh_channel_poll(impl_->channel, 0);
      }
      if (sent == size && (ssh_get_status(impl_->session) & SSH_WRITE_PENDING) == 0) {
        break;
      }
    }
    // The client isn't keeping up. Let go of the lock, so that reads continue.
    std::this_thread::sleep_for(10ms);
  }
  return static_cast<int>(sent);
}

int SSHSession::PopData(char* data, size_t buffer_size) {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_.load()) {
    return -1;
  }
  const int num_read =
      ssh_channel_read_nonblocking(impl_->channel, data, static_cast<uint32_t>(buffer_size), 0);
  if (num_read > 0) {
    return num_read;
  }
  if (num_read == 0 && impl_->alive()) {
    return 0;
  }
  LOG(INFO) << "SSH read ended: "
            << (num_read == SSH_ERROR ? ssh_get_error(impl_->session) : "the caller hung up");
  return -1;
}

// libssh reads as much as it can from the socket, also while sending, so what
// the caller typed can be waiting here with nothing left on the socket.
bool SSHSession::has_pending_data() {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_.load()) {
    return true;
  }
  return ssh_channel_poll(impl_->channel, 0) != 0 || !impl_->alive();
}

std::chrono::milliseconds SSHSession::max_read_wait() const { return 50ms; }

bool SSHSession::close() {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_.load()) {
    return false;
  }
  closed_.store(true);
  if (impl_->session == nullptr) {
    return true;
  }
  if (impl_->channel != nullptr) {
    ssh_channel_send_eof(impl_->channel);
    ssh_channel_close(impl_->channel);
  }
  // This frees the channel.
  ssh_disconnect(impl_->session);
  impl_->channel = nullptr;
#ifdef _WIN32
  shutdown(static_cast<SOCKET>(socket_handle_), SD_SEND);
#else
  shutdown(socket_handle_, SHUT_WR);
#endif // _WIN32
  return true;
}

} // namespace wwiv::bbs
