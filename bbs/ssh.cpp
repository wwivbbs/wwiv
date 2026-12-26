/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2016-2022, WWIV Software Services             */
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
#include "bbs/ssh.h"

#ifdef _WIN32
#define NOCRYPT                /* Disable include of wincrypt.h */
#include <winsock2.h>
#pragma comment(lib, "Ws2_32.lib")
#include "WS2tcpip.h"
#else

#include <arpa/inet.h>
#if defined(__linux__)
#include <netinet/tcp.h>
#endif  // __linux__
#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>

#endif  // _WIN32

#include "cryptlib.h"
#include "core/log.h"
#include "core/net.h"
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

using wwiv::common::RemoteInfo;
using wwiv::common::RemoteSocketIO;
using wwiv::common::RemoteIO;

namespace wwiv::bbs{

struct socket_error: public std::runtime_error {
  socket_error(const std::string& message): std::runtime_error(message) {}
};

static constexpr char WWIV_SSH_KEY_NAME[] = "wwiv_ssh_server";
#define RETURN_IF_ERROR(s) { if (!cryptStatusOK(s)) return false; }
#define OK(s) cryptStatusOK(s)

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

  status = cryptGetPrivateKey(keyset, &context_, CRYPT_KEYID_NAME, WWIV_SSH_KEY_NAME, password_.c_str());
  RETURN_IF_ERROR(status);

  status = cryptKeysetClose(keyset);
  RETURN_IF_ERROR(status);

  return true;
}

bool Key::Create() {
  static bool once = ssh_once_init();
  CRYPT_KEYSET keyset;
  int status = CRYPT_ERROR_INVALID;

  status = cryptCreateContext(&context_, CRYPT_UNUSED, CRYPT_ALGO_RSA);
  RETURN_IF_ERROR(status);

  status = cryptSetAttributeString(context_, CRYPT_CTXINFO_LABEL, WWIV_SSH_KEY_NAME, strlen(WWIV_SSH_KEY_NAME));
  RETURN_IF_ERROR(status);

  // We want 8K keys.
  //status = cryptSetAttribute(context_, CRYPT_CTXINFO_KEYSIZE, 2048 / 8);
  //RETURN_IF_ERROR(status);

  status = cryptGenerateKey(context_);
  RETURN_IF_ERROR(status);

  status = cryptKeysetOpen(&keyset, CRYPT_UNUSED, CRYPT_KEYSET_FILE, filename_.c_str(), CRYPT_KEYOPT_CREATE);
  RETURN_IF_ERROR(status);

  status = cryptAddPrivateKey(keyset, context_, password_.c_str());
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

SSHSession::SSHSession(int socket_handle, const Key& key) : socket_handle_(socket_handle) {
  static bool once = ssh_once_init();
  // GCC 4.9 has issues with assigning this to false in the class.
  closed_.store(false);
  int status = CRYPT_ERROR_INVALID;

  status = cryptCreateSession(&session_, CRYPT_UNUSED, CRYPT_SESSION_SSH_SERVER);
  if (!OK(status)) {
    VLOG(1) << "ERROR: Unable to create SSH session.";
    return;
  }
  
  VLOG(1) << "setting private key.";
  status = cryptSetAttribute(session_, CRYPT_SESSINFO_PRIVATEKEY, key.context());
  if (!OK(status)) {
    VLOG(1) << "ERROR: Failed to set private key";
    return;
  }

  VLOG(1) << "setting socket handle.";
  status = cryptSetAttribute(session_, CRYPT_SESSINFO_NETWORKSOCKET, socket_handle_);
  if (!OK(status)) {
    VLOG(1) << "ERROR adding socket handle!";
    return;
  }

  // Started after the socket is attached, stopped once the handshake ends.
  SilentClientWatchdog watchdog(socket_handle_);

  bool success = false;
  for (int i = 0; i < 10; i++) {
    VLOG(1) << "Looping to activate SSH Session" << status;
    status = cryptSetAttribute(session_, CRYPT_SESSINFO_AUTHRESPONSE, 1);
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
    status = cryptSetAttribute(session_, CRYPT_SESSINFO_ACTIVE, 1);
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
    const auto message = crypt_error_message(session_);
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
    status = cryptSetAttribute(session_, CRYPT_OPTION_NET_READTIMEOUT, 0);
    if (!OK(status)) {
      LOG(ERROR) << "Unable to make SSH reads nonblocking; cryptlib status " << status;
    }

    // Clear out any remaining control messages.
    int bytes_received = 0;
    char buffer[4096];
    status = cryptPopData(session_, buffer, 4096, &bytes_received);
    if (!OK(status)) {
    	VLOG(1) << "ERROR clearing buffer (but that is ok). status: "
    	     << status;
    }

    GetSSHUserNameAndPassword(session_, remote_username_, remote_password_);
    VLOG(1) << "Got Username and Password!";
  }
  initialized_ = success;
}

int SSHSession::PushData(const char* data, size_t size) {
  int bytes_copied = 0;
  VLOG(2) << "SSHSession::PushData: " << std::string(data, size);
  std::lock_guard<std::mutex> lock(mu_);
  int status = cryptPushData(session_, data, size, &bytes_copied);
  if (!OK(status)) return 0;
  status = cryptFlushData(session_);
  if (!OK(status)) return 0;
  return bytes_copied;
}

// cryptlib reports a read timeout only after waiting at least a second for the
// rest of a packet. One that comes back sooner than this was not a wait: it is
// cryptlib giving up on the session, for example a failure it recorded earlier
// and now returns on every call.
static constexpr std::chrono::milliseconds MIN_SSH_READ_TIMEOUT_WAIT{500};

int SSHSession::PopData(char* data, size_t buffer_size) {
  int bytes_copied = 0;
  int status = CRYPT_OK;
  bool waited = false;
  std::lock_guard<std::mutex> lock(mu_);
  for (int attempt = 0; attempt < 2; attempt++) {
    const auto start = std::chrono::steady_clock::now();
    status = cryptPopData(session_, data, buffer_size, &bytes_copied);
    waited = std::chrono::steady_clock::now() - start >= MIN_SSH_READ_TIMEOUT_WAIT;
    if (status != CRYPT_ERROR_TIMEOUT || !waited) {
      break;
    }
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
            << crypt_error_message(session_);
  return -1;
}

bool SSHSession::close() {
  std::lock_guard<std::mutex> lock(mu_);
  if (closed_.load()) {
    return false;
  }
  cryptDestroySession(session_);
  closed_.store(true);
  return true;
}

std::string SSHSession::GetAndClearRemoteUserName() {
  std::string temp = remote_username_;
  remote_username_.clear();
  return temp;
}

std::string SSHSession::GetAndClearRemotePassword() {
  std::string temp = remote_password_;
  remote_password_.clear();
  return temp;
}

static bool socket_avail(SOCKET sock, int seconds) {
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(sock, &fds);

  timeval tv;
  tv.tv_sec = seconds;
  tv.tv_usec = 0;

  int result = select(sock + 1, &fds, 0, 0, &tv);
  if (result == SOCKET_ERROR) {
    throw socket_error("Error on select for socket.");
  }
  return result == 1;
}

// Reads from remote socket using session, writes to socket
static void reader_thread(SSHSession& session, SOCKET socket) {
  constexpr size_t size = 16 * 1024;
  std::unique_ptr<char[]> data = std::make_unique<char[]>(size);
  try {
    while (true) {
      if (session.closed()) {
        break;
      }
      if (!socket_avail(session.socket_handle(), 1)) {
        continue;
      }
      memset(data.get(), 0, size);
      int num_read = session.PopData(data.get(), size);
      if (num_read == -1) {
        // error.
        break;
      }
      if (num_read == 0) {
        // Only packets with no data for us, or part of a packet.
        continue;
      }
      int num_sent = send(socket, data.get(), num_read, 0);
      VLOG(1) << "reader_thread: sent " << num_sent;
    }
  } catch (const socket_error& e) {
    VLOG(1) << e.what();
  }
  closesocket(socket);
}

// Reads from local socket socket, writes to remote socket using session.
static void writer_thread(SSHSession& session, SOCKET socket) {
  constexpr size_t size = 16 * 1024;
  std::unique_ptr<char[]> data = std::make_unique<char[]>(size);
  try {
    while (true) {
        if (session.closed()) {
          break;
        }
      if (!socket_avail(socket, 1)) {
        continue;
      }
      memset(data.get(), 0, size);
      int num_read = recv(socket, data.get(), size, 0);
      if (num_read > 0) {
        int num_sent = session.PushData(data.get(), num_read);
        VLOG(1) << "writer_thread: pushed_data: " << num_sent;
      }
    }
  } catch (const socket_error& e) {
    VLOG(1) << e.what();
  }
  closesocket(socket);
}

IOSSH::IOSSH(SOCKET ssh_socket, Key& key) 
  : ssh_socket_(ssh_socket), session_(ssh_socket, key) {
  static bool initialized = RemoteSocketIO::Initialize();
  if (!ssh_initalize()) {
    VLOG(1) << "ERROR INITIALIZING SSH (ssh_initalize)";
    closesocket(ssh_socket_);
    ssh_socket_ = INVALID_SOCKET;
    return;
  }
  if (!session_.initialized()) {
    //LOG(ERROR) << "ERROR INITIALIZING SSH (SSHSession::initialized)";
    closesocket(ssh_socket_);
    ssh_socket_ = INVALID_SOCKET;
    return;
  }
  io_.reset(new RemoteSocketIO(plain_socket_, false));
  RemoteInfo& info = remote_info();
  info.username = session_.GetAndClearRemoteUserName();
  info.password = session_.GetAndClearRemotePassword();

  initialized_ = true;
}

IOSSH::~IOSSH() {
  if (ssh_receive_thread_.joinable()) {
    ssh_receive_thread_.join();
  }
  if (ssh_send_thread_.joinable()) {
    ssh_send_thread_.join();
  }

  // Release the remote before it happens automatically.
  io_.reset(nullptr);

  std::cerr << "~IOSSH";
}

bool IOSSH::ssh_initalize() {
  sockaddr_in a{};

  SOCKET listener = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (listener == INVALID_SOCKET) {
#ifdef _WIN32    
    int last_error = WSAGetLastError();
#else
    int last_error = errno;
#endif
    VLOG(1) << "WSAGetLastError: " << last_error;
    return false;
  }

  // IP, localhost, any port.
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = 0;

  int result = bind(listener, reinterpret_cast<struct sockaddr*>(&a), sizeof(a));
  if (result == SOCKET_ERROR) {
    closesocket(listener);
    return false;
  }

  result = listen(listener, 1);
  if (result == SOCKET_ERROR) {
    closesocket(listener);
    return false;
  }

  socklen_t addr_len = sizeof(a);
  result = getsockname(listener, reinterpret_cast<struct sockaddr*>(&a), &addr_len);
  if (result == SOCKET_ERROR) {
    closesocket(listener);
    return false;
  }

  SOCKET pipe_socket = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
  result = connect(pipe_socket, reinterpret_cast<struct sockaddr*>(&a), addr_len);
  if (result == SOCKET_ERROR) {
    closesocket(listener);
    return false;
  }

  plain_socket_ = accept(listener, reinterpret_cast<struct sockaddr*>(&a), &addr_len);
  if (plain_socket_ == INVALID_SOCKET) {
    closesocket(listener);
    closesocket(pipe_socket);
    return false;
  }

  // Since we'll only ever accept one connection, we can close
  // the listener socket.
  closesocket(listener);

  // assign and start the threads.
  ssh_receive_thread_ = std::thread(reader_thread, std::ref(session_), pipe_socket);
  ssh_send_thread_ = std::thread(writer_thread, std::ref(session_), pipe_socket);
  return true;
}

bool IOSSH::open() { 
  if (!initialized_) return false;  
  
  remote_info().address = wwiv::core::GetRemotePeerAddress(ssh_socket_).value_or("");
  return io_->open(); 
}

void IOSSH::close(bool temporary) { 
  if (!initialized_) return;
  if (!temporary) {
    session_.close();
  }
  io_->close(temporary);
}

unsigned char IOSSH::getW() { 
  if (!initialized_) return 0;
  return io_->getW();
}
bool IOSSH::disconnect() {
  if (!initialized_) return false;
  return io_->disconnect();
}
void IOSSH::purgeIn() { 
  if (!initialized_) return;
  io_->purgeIn();
}
unsigned int IOSSH::put(unsigned char ch) { 
  if (!initialized_) return 0;
  return io_->put(ch);
}
unsigned int IOSSH::read(char *buffer, unsigned int count) {
  if (!initialized_) return 0;
  return io_->read(buffer, count);
}
unsigned int IOSSH::write(const char *buffer, unsigned int count, bool bNoTranslation) {
  if (!initialized_) return 0;
  return io_->write(buffer, count, bNoTranslation);
}
bool IOSSH::connected() { 
  if (!initialized_) return false;
  return io_->connected(); 
}

bool IOSSH::incoming() {
  if (!initialized_) return false;
  return io_->incoming();
}

unsigned int IOSSH::GetHandle() const { 
  if (!initialized_) return false;
  return io_->GetHandle();
}

unsigned int IOSSH::GetDoorHandle() const {
  if (!initialized_) return false;
  return io_->GetDoorHandle();
}

void IOSSH::set_binary_mode(bool b) {
  RemoteIO::set_binary_mode(b);
  if (io_) {
    io_->set_binary_mode(b);
  }
}

} // namespace wwiv::bbs
