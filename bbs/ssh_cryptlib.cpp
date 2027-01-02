/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2016-2026, WWIV Software Services             */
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
// The parts of bbs/ssh.h that need an SSH library, using cryptlib
// (WWIV_SSH=cryptlib). See also ssh_libssh.cpp.
#include "bbs/ssh.h"

#ifdef _WIN32
#define NOCRYPT                /* Disable include of wincrypt.h */
#include <winsock2.h>
#include "WS2tcpip.h"
#else

#if defined(__linux__)
#include <netinet/tcp.h>
#endif  // __linux__
#include <sys/types.h>
#include <sys/socket.h>

#endif  // _WIN32

#include "cryptlib.h"
#include "core/log.h"
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace wwiv::bbs {

static constexpr char WWIV_SSH_KEY_NAME[] = "wwiv_ssh_server";
#define RETURN_IF_ERROR(s) { if (!cryptStatusOK(s)) return false; }
#define OK(s) cryptStatusOK(s)

const char* const Key::FILENAME = "wwiv.key";

struct Key::Impl {
  int context{0};
};

Key::Key(const std::string& filename, const std::string& password)
    : filename_(filename), password_(password), impl_(std::make_unique<Impl>()) {}

Key::~Key() = default;

struct SSHSession::Impl {
  int session{0};
};

static bool ssh_once_init() {
  // This only should be called once.
  int status = cryptInit();
  return OK(status);
}

bool Key::Open() {
  static bool once = ssh_once_init();
  CRYPT_KEYSET keyset;
  int status = cryptKeysetOpen(&keyset, CRYPT_UNUSED, CRYPT_KEYSET_FILE, filename_.c_str(), CRYPT_KEYOPT_NONE);
  RETURN_IF_ERROR(status);

  status = cryptGetPrivateKey(keyset, &impl_->context, CRYPT_KEYID_NAME, WWIV_SSH_KEY_NAME, password_.c_str());
  RETURN_IF_ERROR(status);

  status = cryptKeysetClose(keyset);
  RETURN_IF_ERROR(status);

  return true;
}

bool Key::Create() {
  static bool once = ssh_once_init();
  CRYPT_KEYSET keyset;
  int status = CRYPT_ERROR_INVALID;

  status = cryptCreateContext(&impl_->context, CRYPT_UNUSED, CRYPT_ALGO_RSA);
  RETURN_IF_ERROR(status);

  status = cryptSetAttributeString(impl_->context, CRYPT_CTXINFO_LABEL, WWIV_SSH_KEY_NAME, strlen(WWIV_SSH_KEY_NAME));
  RETURN_IF_ERROR(status);

  // We want 8K keys.
  //status = cryptSetAttribute(impl_->context, CRYPT_CTXINFO_KEYSIZE, 2048 / 8);
  //RETURN_IF_ERROR(status);

  status = cryptGenerateKey(impl_->context);
  RETURN_IF_ERROR(status);

  status = cryptKeysetOpen(&keyset, CRYPT_UNUSED, CRYPT_KEYSET_FILE, filename_.c_str(), CRYPT_KEYOPT_CREATE);
  RETURN_IF_ERROR(status);

  status = cryptAddPrivateKey(keyset, impl_->context, password_.c_str());
  RETURN_IF_ERROR(status);

  status = cryptKeysetClose(keyset);
  RETURN_IF_ERROR(status);

  return true;
}

// Retry only on conditions that mean the handshake is still in progress.
// CRYPT_ENVELOPE_RESOURCE is the normal SSH-server signal that the client
// has offered credentials and the caller must set CRYPT_SESSINFO_AUTHRESPONSE
// before activating the session again. CRYPT_ERROR_TIMEOUT is a read or write
// timeout while the client is still connected; CRYPT_ERROR_INCOMPLETE means
// the handshake has not finished. Other cryptlib errors (CRYPT_ERROR_BADDATA,
// CRYPT_ERROR_READ, CRYPT_ERROR_WRITE, CRYPT_ERROR_NOTAVAIL, and so on) mean
// a failed handshake or a dead peer, and retrying only delays exit.
static bool is_retryable_ssh_status(int status) {
  return status == CRYPT_ENVELOPE_RESOURCE || status == CRYPT_ERROR_TIMEOUT ||
         status == CRYPT_ERROR_INCOMPLETE;
}

static std::string crypt_error_message(CRYPT_HANDLE handle) {
  char message[512];
  int length = 0;
  if (!OK(cryptGetAttributeString(handle, CRYPT_ATTRIBUTE_ERRORMESSAGE, message, &length))) {
    return {};
  }
  if (length <= 0 || length >= static_cast<int>(sizeof(message))) {
    return {};
  }
  return {message, static_cast<std::string::size_type>(length)};
}

static bool GetSSHUserNameAndPassword(CRYPT_HANDLE session, std::string& username, std::string& password) {
  char username_str[CRYPT_MAX_TEXTSIZE + 1];
  char password_str[CRYPT_MAX_TEXTSIZE + 1];
  int usernameLength = 0;
  int passwordLength = 0;

  username.clear();
  password.clear();

  // Get the user name and password
  if (!OK(cryptGetAttributeString(session, CRYPT_SESSINFO_USERNAME, username_str, &usernameLength))) {
    return false;
  }
  username_str[usernameLength] = '\0';

  if (!OK(cryptGetAttributeString(session, CRYPT_SESSINFO_PASSWORD, password_str, &passwordLength))) {
    return false;
  }
  password_str[passwordLength] = '\0';
  username.assign(username_str);
  password.assign(password_str);

  return true;
}

// How long an SSH client has to send its first byte. Scanner bots often
// connect to the SSH port and send nothing, or send something that is not
// SSH and then hang up much later. cryptlib waits 30 seconds for the
// client's identification string, and the activation loop below retries a
// read timeout up to 10 times, so such a client can hold a BBS node for up
// to 300 seconds. The whole handshake timeout cannot simply be shortened,
// because it also covers a real user typing the SSH password, so only
// connections that have not sent anything at all are cut off early.
static constexpr int SSH_CLIENT_FIRST_BYTE_TIMEOUT_SECONDS = 15;

// Returns the number of payload bytes the peer has sent on this TCP
// connection so far, including bytes cryptlib has already read, or -1 if
// that cannot be determined on this platform or socket.
static int64_t tcp_bytes_received(int socket_handle) {
#ifdef _WIN32
  // SIO_TCP_INFO and TCP_INFO_v0 (Windows 10 1703 and later) are declared
  // here so this builds whatever Windows SDK version WWIV targets.
  constexpr DWORD sio_tcp_info = _WSAIORW(IOC_VENDOR, 39);
  struct tcp_info_v0 {
    int state;
    ULONG mss;
    ULONG64 connection_time_ms;
    BOOLEAN timestamps_enabled;
    ULONG rtt_us;
    ULONG min_rtt_us;
    ULONG bytes_in_flight;
    ULONG cwnd;
    ULONG snd_wnd;
    ULONG rcv_wnd;
    ULONG rcv_buf;
    ULONG64 bytes_out;
    ULONG64 bytes_in;
    ULONG bytes_reordered;
    ULONG bytes_retrans;
    ULONG fast_retrans;
    ULONG dup_acks_in;
    ULONG timeout_episodes;
    UCHAR syn_retrans;
  };
  tcp_info_v0 info{};
  ULONG version = 0;
  DWORD returned = 0;
  if (WSAIoctl(static_cast<SOCKET>(socket_handle), sio_tcp_info, &version, sizeof(version),
               &info, sizeof(info), &returned, nullptr, nullptr) != 0) {
    return -1;
  }
  return static_cast<int64_t>(info.bytes_in);
#elif defined(__linux__)
  // The kernel's struct tcp_info has grown over time by appending fields.
  // glibc's copy in <netinet/tcp.h> ends before tcpi_bytes_received, and
  // <linux/tcp.h> cannot be included alongside it, so read the field from
  // the raw bytes the kernel returns. tcpi_bytes_received is a 64-bit value
  // at offset 128 in the kernel ABI.
  constexpr size_t bytes_received_offset = 128;
  alignas(8) unsigned char buf[256] = {};
  socklen_t len = sizeof(buf);
  if (getsockopt(socket_handle, IPPROTO_TCP, TCP_INFO, buf, &len) != 0) {
    return -1;
  }
  if (len < bytes_received_offset + sizeof(uint64_t)) {
    return -1;
  }
  uint64_t bytes_received = 0;
  std::memcpy(&bytes_received, buf + bytes_received_offset, sizeof(bytes_received));
  return static_cast<int64_t>(bytes_received);
#else
  (void)socket_handle;
  return -1;
#endif  // _WIN32
}

// Shuts down a connection whose client has not sent anything within
// SSH_CLIENT_FIRST_BYTE_TIMEOUT_SECONDS, unless the handshake finishes
// first. Clients that have sent data, such as a user still typing the SSH
// password, are left to cryptlib's normal handshake timeout.
class SilentClientWatchdog {
public:
  explicit SilentClientWatchdog(int socket_handle) : socket_handle_(socket_handle) {
    if (tcp_bytes_received(socket_handle_) < 0) {
      // Cannot tell whether the client has sent anything; do nothing.
      return;
    }
    thread_ = std::thread([this] { Run(); });
  }

  ~SilentClientWatchdog() { Stop(); }

  SilentClientWatchdog(const SilentClientWatchdog&) = delete;
  SilentClientWatchdog& operator=(const SilentClientWatchdog&) = delete;

  // True if the watchdog shut the connection down because the client sent
  // nothing. On Windows, shutdown() from another thread may not wake a
  // select() inside cryptlib, so the handshake can still end with a timeout.
  bool fired() const {
    std::lock_guard<std::mutex> lock(mu_);
    return fired_;
  }

  void Stop() {
    {
      std::lock_guard<std::mutex> lock(mu_);
      stopped_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) {
      thread_.join();
    }
  }

private:
  void Run() {
    std::unique_lock<std::mutex> lock(mu_);
    if (cv_.wait_for(lock, std::chrono::seconds(SSH_CLIENT_FIRST_BYTE_TIMEOUT_SECONDS),
                     [this] { return stopped_; })) {
      return;
    }
    // Keep holding the lock so Stop() cannot run while the socket is checked
    // and shut down. Stop() releases the lock before joining this thread.
    if (stopped_) {
      return;
    }
    if (tcp_bytes_received(socket_handle_) == 0) {
      fired_ = true;
      LOG(INFO) << "SSH client sent nothing within " << SSH_CLIENT_FIRST_BYTE_TIMEOUT_SECONDS
                << " seconds; closing the connection.";
#ifdef _WIN32
      shutdown(static_cast<SOCKET>(socket_handle_), SD_BOTH);
#else
      shutdown(socket_handle_, SHUT_RDWR);
#endif  // _WIN32
    }
  }

  const int socket_handle_;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  bool stopped_{false};
  bool fired_{false};
  std::thread thread_;
};

SSHSession::SSHSession(int socket_handle, const Key& key)
    : impl_(std::make_unique<Impl>()), socket_handle_(socket_handle) {
  static bool once = ssh_once_init();
  int status = CRYPT_ERROR_INVALID;

  status = cryptCreateSession(&impl_->session, CRYPT_UNUSED, CRYPT_SESSION_SSH_SERVER);
  if (!OK(status)) {
    VLOG(1) << "ERROR: Unable to create SSH session.";
    return;
  }
  
  VLOG(1) << "setting private key.";
  status = cryptSetAttribute(impl_->session, CRYPT_SESSINFO_PRIVATEKEY, key.impl().context);
  if (!OK(status)) {
    VLOG(1) << "ERROR: Failed to set private key";
    return;
  }

  VLOG(1) << "setting socket handle.";
  status = cryptSetAttribute(impl_->session, CRYPT_SESSINFO_NETWORKSOCKET, socket_handle_);
  if (!OK(status)) {
    VLOG(1) << "ERROR adding socket handle!";
    return;
  }

  // Started after the socket is attached, stopped once the handshake ends.
  SilentClientWatchdog watchdog(socket_handle_);

  bool success = false;
  for (int i = 0; i < 10; i++) {
    VLOG(1) << "Looping to activate SSH Session" << status;
    status = cryptSetAttribute(impl_->session, CRYPT_SESSINFO_AUTHRESPONSE, 1);
    if (!OK(status)) {
      VLOG(1) << "Error setting CRYPT_SESSINFO_AUTHRESPONSE " << status;
      if (!is_retryable_ssh_status(status)) {
        break;
      }
      if (status == CRYPT_ERROR_TIMEOUT && watchdog.fired()) {
        LOG(INFO) << "SSH handshake timed out after the silent-client watchdog closed the connection.";
        break;
      }
      continue;
    }
    status = cryptSetAttribute(impl_->session, CRYPT_SESSINFO_ACTIVE, 1);
    if (OK(status)) {
      VLOG(1) << "Success setting CRYPT_SESSINFO_ACTIVE " << status;
      success = true;
      break;
    }
    VLOG(1) << "Error setting CRYPT_SESSINFO_ACTIVE " << status;
    if (!is_retryable_ssh_status(status)) {
      break;
    }
    if (status == CRYPT_ERROR_TIMEOUT && watchdog.fired()) {
      LOG(INFO) << "SSH handshake timed out after the silent-client watchdog closed the connection.";
      break;
    }
  }

  watchdog.Stop();

#ifdef PAUSE_ON_SSH_CONNECT_FOR_DEBUGGER
  LOG(ERROR) << "Waiting for debugger..." <<;
  getchar();
#endif  // PAUSE_ON_SSH_CONNECT_FOR_DEBUGGER

  if (!success) {
    const auto message = crypt_error_message(impl_->session);
    if (message.empty()) {
      LOG(ERROR) << "Failed to activate SSH session; cryptlib status " << status;
    } else {
      LOG(ERROR) << "Failed to activate SSH session; cryptlib status " << status << ": " << message;
    }
  } else {
    // From here on reads never wait. reader_thread only calls PopData once the
    // socket is readable, and what is readable may be packets that carry no data
    // for us: a window adjust, a channel request, a keepalive. A read with a
    // timeout consumes those and then waits the whole timeout for a data packet
    // while mu_ is held, which stops all output to the caller for that long.
    status = cryptSetAttribute(impl_->session, CRYPT_OPTION_NET_READTIMEOUT, 0);
    if (!OK(status)) {
      LOG(ERROR) << "Unable to make SSH reads nonblocking; cryptlib status " << status;
    }

    // Clear out any remaining control messages.
    int bytes_received = 0;
    char buffer[4096];
    status = cryptPopData(impl_->session, buffer, 4096, &bytes_received);
    if (!OK(status)) {
    	VLOG(1) << "ERROR clearing buffer (but that is ok). status: "
    	     << status;
    }

    GetSSHUserNameAndPassword(impl_->session, remote_username_, remote_password_);
    VLOG(1) << "Got Username and Password!";
  }
  initialized_ = success;
}

SSHSession::~SSHSession() { close(); }

int SSHSession::PushData(const char* data, size_t size) {
  int bytes_copied = 0;
  VLOG(2) << "SSHSession::PushData: " << std::string(data, size);
  std::lock_guard<std::mutex> lock(mu_);
  int status = cryptPushData(impl_->session, data, size, &bytes_copied);
  if (!OK(status)) return 0;
  status = cryptFlushData(impl_->session);
  if (!OK(status)) return 0;
  return bytes_copied;
}

// cryptlib reports a read timeout only after waiting at least a second for the
// rest of a packet. One that comes back sooner than this was not a wait. It is
// either a failure that cryptlib recorded earlier and now returns on every call,
// or more than 10 packets in a row without data for us, such as the window
// adjusts that a client sends during a download. Then the next call goes on.
static constexpr std::chrono::milliseconds MIN_SSH_READ_TIMEOUT_WAIT{500};

// How many times in a row PopData asks before it takes the first of those two
// to be the reason. Neither one waits, so this takes no time.
static constexpr int MAX_SSH_READ_ATTEMPTS = 1000;

int SSHSession::PopData(char* data, size_t buffer_size) {
  int bytes_copied = 0;
  int status = CRYPT_OK;
  bool waited = false;
  int waits = 0;
  std::lock_guard<std::mutex> lock(mu_);
  for (int attempt = 0; attempt < MAX_SSH_READ_ATTEMPTS && waits < 2; attempt++) {
    const auto start = std::chrono::steady_clock::now();
    status = cryptPopData(impl_->session, data, buffer_size, &bytes_copied);
    waited = std::chrono::steady_clock::now() - start >= MIN_SSH_READ_TIMEOUT_WAIT;
    if (status != CRYPT_ERROR_TIMEOUT) {
      break;
    }
    if (!waited) {
      continue;
    }
    waits++;
    // cryptlib waited and timed out. Usually the rest of a packet has not
    // arrived yet; cryptlib keeps its place in it and the connection is still
    // good. But the wait can also be a reply that could not be sent, which
    // cryptlib records as a failure for good. Asking once more tells them apart:
    // a recorded failure comes straight back, and otherwise this is a read that
    // does not wait.
  }
  if (OK(status)) {
    return bytes_copied;
  }
  if (status == CRYPT_ERROR_TIMEOUT && waited) {
    // Still waiting for the rest of a packet. The caller reads again when the
    // socket has more.
    return 0;
  }
  // cryptlib keeps one message per session, so the text may come from a write.
  LOG(INFO) << "SSH read ended; cryptlib status " << status << ": "
            << crypt_error_message(impl_->session);
  return -1;
}

bool SSHSession::has_pending_data() {
  // reader_thread only reads from cryptlib when the socket is readable.
  return false;
}

std::chrono::milliseconds SSHSession::max_read_wait() const { return std::chrono::seconds(1); }

bool SSHSession::close() {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_.load()) {
    return false;
  }
  cryptDestroySession(impl_->session);
  closed_.store(true);
  return true;
}

}  // namespace wwiv::bbs
