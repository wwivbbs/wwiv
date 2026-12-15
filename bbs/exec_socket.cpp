/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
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
/*                                                                        */
/**************************************************************************/
#include "bbs/exec_socket.h"

#include "bbs/wwivfoss_inband.h"

#include "core/file.h"
#include "core/log.h"
#include "core/net.h"
#include "core/os.h"
#include "core/strings.h"
#include "fmt/format.h"
#include <cerrno>
#include <chrono>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <WS2tcpip.h>
#include <afunix.h>
#include <MSWSock.h>
#elif defined(__unix__)
#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <poll.h>
#include <sys/un.h>
#include <sys/wait.h>
#endif

namespace wwiv::bbs {

using namespace wwiv::core;
using namespace wwiv::strings;

static bool SetBlockingMode(SOCKET sock, bool blocking_mode) {
  if (sock == INVALID_SOCKET) {
    return false;
  }

#ifdef _WIN32
  u_long nonblocking = blocking_mode ? 0 : 1;
  return ioctlsocket(sock, FIONBIO, &nonblocking) == NO_ERROR;
#else // _WIN32
  int flags = fcntl(sock, F_GETFL, 0 /* ignored */);
  if (flags == -1) {
    return false;
  }
  flags = blocking_mode ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK);
  return fcntl(sock, F_SETFL, flags) != -1;
#endif // _WIN32
}

ExecSocket::ExecSocket(const std::filesystem::path& dir, uint16_t port, exec_socket_type_t type)
    : dir_(dir), type_(type) {
  stop_.store(false);

  const int af = (type == exec_socket_type_t::unix_domain) ? AF_UNIX : AF_INET;
  server_socket_ = socket(af, SOCK_STREAM, 0);
  if (server_socket_ == -1) {
    LOG(ERROR) << "socket error";
    server_socket_ = INVALID_SOCKET;
    return;
  }

  if (type == exec_socket_type_t::unix_domain) {
    struct sockaddr_un addr {};
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    auto p = path();
    File::Remove(p);
    to_char_array(addr.sun_path, p.string());
    if (bind(server_socket_, (struct sockaddr*)&addr, sizeof(addr)) == -1) {
      LOG(ERROR) << "bind error";
      server_socket_ = INVALID_SOCKET;
      return;
    }

  } else {
    // port
    struct sockaddr_in my_addr {};
    memset(&my_addr, 0, sizeof(sockaddr_in));

    int optval = 1;
    if (setsockopt(server_socket_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<char*>(&optval),
                   sizeof(optval)) == -1) {
      LOG(ERROR) << "Unable to create socket [SO_REUSEADDR]";
      server_socket_ = INVALID_SOCKET;
      return;
    }
    if (setsockopt(server_socket_, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<char*>(&optval),
                   sizeof(optval)) == -1) {
      LOG(ERROR) << "Unable to create socket [SO_KEEPALIVE]";
      server_socket_ = INVALID_SOCKET;
      return;
    }
    // Try to set nodelay.
    setsockopt(server_socket_, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char*>(&optval),
               sizeof(optval));

    my_addr.sin_family = AF_INET;
    my_addr.sin_port = htons(port);
    memset(&(my_addr.sin_zero), 0, 8);
    // Doors are always local child processes, so only listen on loopback;
    // otherwise a remote host could connect first and take the caller's
    // door session (#1874).
    my_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server_socket_, reinterpret_cast<sockaddr*>(&my_addr), sizeof(my_addr)) == -1) {
      // throw socket_error(msg);
      LOG(ERROR) << "bind error";
      server_socket_ = INVALID_SOCKET;
      return;
    }

    struct sockaddr_in sin_port;
    socklen_t len = sizeof(sockaddr_in);
    if (getsockname(server_socket_, (struct sockaddr*)&sin_port, &len) == -1) {
      LOG(ERROR) << "getsockname error";
      return;
    }
    port_ = ntohs(sin_port.sin_port);
    VLOG(1) << "Bound to port: " << port_;
  }

  if (listen(server_socket_, 1) == -1) {
    LOG(ERROR) << "listen error";
    server_socket_ = INVALID_SOCKET;
    return;
  }
}

ExecSocket::~ExecSocket() {
  if (client_socket_ != INVALID_SOCKET) {
    closesocket(client_socket_);
  }
  if (server_socket_ != -1) {
    closesocket(server_socket_);
  }
}


// static
bool ExecSocket::is_loopback_address(const sockaddr* addr, socklen_t len) {
  if (addr == nullptr || len < static_cast<socklen_t>(sizeof(addr->sa_family))) {
    return false;
  }
  if (addr->sa_family == AF_INET) {
    if (len < static_cast<socklen_t>(sizeof(sockaddr_in))) {
      return false;
    }
    const auto* in = reinterpret_cast<const sockaddr_in*>(addr);
    return (ntohl(in->sin_addr.s_addr) >> 24) == 127;
  }
  if (addr->sa_family == AF_INET6) {
    if (len < static_cast<socklen_t>(sizeof(sockaddr_in6))) {
      return false;
    }
    const auto* in6 = reinterpret_cast<const sockaddr_in6*>(addr);
    const auto* b = in6->sin6_addr.s6_addr;
    for (int i = 0; i < 10; i++) {
      if (b[i] != 0) {
        return false;
      }
    }
    if (b[10] == 0xff && b[11] == 0xff) {
      // IPv4-mapped (::ffff:a.b.c.d)
      return b[12] == 127;
    }
    // ::1
    return b[10] == 0 && b[11] == 0 && b[12] == 0 && b[13] == 0 && b[14] == 0 && b[15] == 1;
  }
  return false;
}

// The numeric address in ss, for logging.
static std::string peer_address(const sockaddr_storage& ss) {
  char buf[INET6_ADDRSTRLEN]{};
  const void* a = nullptr;
  if (ss.ss_family == AF_INET) {
    a = &reinterpret_cast<const sockaddr_in*>(&ss)->sin_addr;
  } else if (ss.ss_family == AF_INET6) {
    a = &reinterpret_cast<const sockaddr_in6*>(&ss)->sin6_addr;
  }
  if (a == nullptr || inet_ntop(ss.ss_family, a, buf, sizeof(buf)) == nullptr) {
    return fmt::format("(unknown; family {})", static_cast<int>(ss.ss_family));
  }
  return buf;
}

std::string ExecSocket::listen_address() const {
  if (type_ != exec_socket_type_t::port || server_socket_ == INVALID_SOCKET) {
    return {};
  }
  sockaddr_in addr{};
  socklen_t len = sizeof(addr);
  if (getsockname(server_socket_, reinterpret_cast<sockaddr*>(&addr), &len) != 0 ||
      addr.sin_family != AF_INET) {
    return {};
  }
  char buf[INET_ADDRSTRLEN]{};
  if (inet_ntop(AF_INET, &addr.sin_addr, buf, sizeof(buf)) == nullptr) {
    return {};
  }
  return buf;
}

std::optional<int> ExecSocket::accept() {
  VLOG(1) << "ExecSocket::accept()";
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);

  for (;;) {
    const auto remaining = std::chrono::duration_cast<std::chrono::microseconds>(
        deadline - std::chrono::steady_clock::now());
    if (remaining.count() <= 0) {
      break;
    }
    struct timeval tv {};
    tv.tv_sec = static_cast<long>(remaining.count() / 1000000);
    tv.tv_usec = static_cast<long>(remaining.count() % 1000000);
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(server_socket_, &rfds);

    if (select(static_cast<int>(server_socket_ + 1), &rfds, nullptr, nullptr, &tv) <= 0) {
      break;
    }
    client_socket_ = ::accept(server_socket_, nullptr, nullptr);
    if (client_socket_ == INVALID_SOCKET) {
      break;
    }
    if (type_ == exec_socket_type_t::port) {
      // Only the door (a local child process) may connect (#1874).
      sockaddr_storage peer{};
      socklen_t peer_len = sizeof(peer);
      if (getpeername(client_socket_, reinterpret_cast<sockaddr*>(&peer), &peer_len) != 0 ||
          !is_loopback_address(reinterpret_cast<sockaddr*>(&peer), peer_len)) {
        LOG(WARNING) << "ExecSocket: rejected non-loopback connection from: "
                     << peer_address(peer);
        closesocket(client_socket_);
        client_socket_ = INVALID_SOCKET;
        continue;
      }
    }
    SetBlockingMode(client_socket_, false);
    VLOG(1) << "Accepted: ";
    return {static_cast<int>(client_socket_)};
  }
  LOG(ERROR) << "accept error";
  return std::nullopt;
}

[[nodiscard]] inline std::filesystem::path ExecSocket::path() const {
  return wwiv::core::FilePath(dir_, "wwivexec.sock");
}

std::string ExecSocket::z() const { 
  if (type_ == exec_socket_type_t::port) {
    return fmt::format("{}", port_);
  }
  return path().string();
}

// static 
bool ExecSocket::process_still_active(EXEC_SOCKET_HANDLE h) {
#ifdef _WIN32
  DWORD dwExitCode;
  if (GetExitCodeProcess(h, &dwExitCode) && dwExitCode != STILL_ACTIVE) {
    VLOG(1) << "Process exited. Ending pump_socket";
    return false;
  }
  return true;
#elif defined(__unix__)
  // WNOWAIT leaves the child to be reaped by the caller, so it still gets
  // the door's real exit status.
  siginfo_t info{};
  if (waitid(P_PID, static_cast<id_t>(h), &info, WEXITED | WNOHANG | WNOWAIT) == -1) {
    // ECHILD: already reaped (or not our child), so it isn't running.
    VLOG(2) << "waitid failed; errno: " << errno;
    return errno == EINTR;
  }
  if (info.si_pid == 0) {
    return true;
  }
  VLOG(1) << "child exited; code: " << info.si_code << "; status: " << info.si_status;
  return false;
#endif
}

static bool wait_for_exit(EXEC_SOCKET_HANDLE h, SOCKET sock, std::string& to_door,
                          std::chrono::milliseconds timeout);
static bool would_block();
static int send_some(SOCKET sock, const std::string& data);

// So a send to a door that's gone returns an error instead of raising SIGPIPE.
#ifdef MSG_NOSIGNAL
static constexpr int send_flags = MSG_NOSIGNAL;
#else
static constexpr int send_flags = 0;
#endif

// Closes the door's side of the connection both ways, so the door sees the
// caller go (DOSBox-X drops DCD; a native door reads EOF).
static void shutdown_door_socket(SOCKET sock) {
#ifdef _WIN32
  shutdown(sock, SD_BOTH);
#else
  shutdown(sock, SHUT_RDWR);
#endif
}

// Bytes moved per recv/read, reads per side per pass, and how long an idle
// pass waits for the door before checking the caller again (#1736).
static constexpr size_t pump_buffer_size = 16 * 1024;
static constexpr int max_reads_per_pass = 16;
static constexpr std::chrono::milliseconds idle_wait{10};
static constexpr std::chrono::milliseconds process_check_interval{250};
// How much caller input is queued for the door before we stop reading more.
static constexpr size_t max_queued = 64 * 1024;

// Waits up to timeout for sock to have something to read (or to close).
static void wait_readable(SOCKET sock, std::chrono::milliseconds timeout) {
#ifdef _WIN32
  WSAPOLLFD p{};
  p.fd = sock;
  p.events = POLLRDNORM;
  WSAPoll(&p, 1, static_cast<INT>(timeout.count()));
#else
  pollfd p{};
  p.fd = sock;
  p.events = POLLIN;
  poll(&p, 1, static_cast<int>(timeout.count()));
#endif
}

// How long, once the door's process has exited, we keep passing on what it
// left in the socket. Normally the socket is empty or closed long before;
// the cap is for a socket some other process still holds and writes to.
static constexpr std::chrono::seconds drain_after_exit{5};

// Reads what the door sent before it exited, until the socket is empty or
// closed (or drain_after_exit passes), handing each read to on_data. A door
// often sends its last bytes (a Zmodem sender's final frames) just before
// exiting; returning without them would lose them.
template <typename F> static void drain_door_output(SOCKET sock, char* buf, size_t len, F on_data) {
  const auto deadline = std::chrono::steady_clock::now() + drain_after_exit;
  while (std::chrono::steady_clock::now() < deadline) {
    const auto n = recv(sock, buf, static_cast<int>(len), 0);
    if (n <= 0) {
      return;
    }
    on_data(buf, static_cast<size_t>(n));
  }
}

pump_socket_result_t ExecSocket::pump_socket(EXEC_SOCKET_HANDLE hProcess, SOCKET sock, wwiv::common::RemoteIO& io) {
  wwiv::common::ScopedBinaryMode binary_mode(io, binary_);
  if (wwivfoss_) {
    return pump_socket_wwivfoss(hProcess, sock, io);
  }
  using clock = std::chrono::steady_clock;
  char buf[pump_buffer_size];
  // Caller input the door's socket hasn't taken yet.
  std::string to_door;
  auto last_process_check = clock::now();
  // Gives the door its grace period to exit; it may still be saving its
  // data. Keys the caller typed meanwhile are dropped, so they don't run as
  // BBS commands once we're back.
  auto wait_for_door = [&]() {
    std::string nothing;
    const auto exited = wait_for_exit(hProcess, sock, nothing, exit_grace_);
    io.purgeIn();
    return exited ? pump_socket_result_t::process_exit : pump_socket_result_t::socket_error;
  };
  while (!stop_.load()) {
    bool busy = false;
    // Drain what the door has sent, capped so a door that never stops
    // writing can't starve the caller's side.
    for (int i = 0; i < max_reads_per_pass; i++) {
      const auto num_read = recv(sock, buf, sizeof(buf), 0);
      if (num_read < 0 && would_block()) {
        break;
      }
      if (num_read <= 0) {
        // Closed, or failed (the door reset its connection): either way the
        // door is on its way out.
        VLOG(1) << "Exiting pump_socket: door closed its socket.";
        return wait_for_door();
      }
      busy = true;
      io.write(buf, static_cast<unsigned int>(num_read));
    }

    if (!io.connected()) {
      VLOG(1) << "Exiting pump_socket: Caller Hung up; closing the door's socket.";
      shutdown_door_socket(sock);
      return wait_for_door();
    }

    // Queue what the caller typed; stop reading once enough is queued, so a
    // door that isn't reading just leaves it waiting in the caller's queue.
    for (int i = 0; i < max_reads_per_pass && to_door.size() < max_queued && io.incoming();
         i++) {
      const auto num_read = io.read(buf, sizeof(buf));
      if (num_read == 0) {
        break;
      }
      busy = true;
      to_door.append(buf, num_read);
    }

    if (!to_door.empty()) {
      const auto n = send_some(sock, to_door);
      if (n < 0) {
        VLOG(1) << "Exiting pump_socket: write to the door's socket failed.";
        return wait_for_door();
      }
      if (n > 0) {
        to_door.erase(0, static_cast<size_t>(n));
        busy = true;
      }
    }

    if (clock::now() - last_process_check >= process_check_interval) {
      last_process_check = clock::now();
      if (!process_still_active(hProcess)) {
        drain_door_output(sock, buf, sizeof(buf), [&io](const char* data, size_t n) {
          io.write(data, static_cast<unsigned int>(n));
        });
        return pump_socket_result_t::process_exit;
      }
    }
    if (!busy) {
      // Wakes as soon as the door sends anything. The caller's input arrives
      // through RemoteIO (a reader thread's queue, SSH, or a pipe), which has
      // nothing to wait on, so the timeout bounds how long keys wait.
      wait_readable(sock, idle_wait);
    }
  }
  return pump_socket_result_t::process_exit;
}

void ExecSocket::enable_wwivfoss(const wwivfoss_options_t& options) { wwivfoss_ = options; }

static bool would_block() {
#ifdef _WIN32
  return WSAGetLastError() == WSAEWOULDBLOCK;
#else
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
}

// One non-blocking send of as much of data as the socket will take. Returns
// bytes sent (0 if the socket is full), or -1 on error.
static int send_some(SOCKET sock, const std::string& data) {
  const auto n = send(sock, data.data(), static_cast<int>(data.size()), send_flags);
  if (n >= 0) {
    return static_cast<int>(n);
  }
  return would_block() ? 0 : -1;
}

// Waits up to timeout for the process to exit. Meanwhile keeps sending
// to_door and throws away whatever the door sends, so it can't get stuck
// writing to us. The drain is capped per pass so a door that never stops
// writing can't keep us from sending to_door or checking the deadline.
static bool wait_for_exit(EXEC_SOCKET_HANDLE h, SOCKET sock, std::string& to_door,
                          std::chrono::milliseconds timeout) {
  static constexpr int max_reads = 16;
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  char buf[1024];
  for (;;) {
    if (!ExecSocket::process_still_active(h)) {
      return true;
    }
    if (std::chrono::steady_clock::now() >= deadline) {
      return false;
    }
    bool busy = false;
    if (!to_door.empty()) {
      if (const auto n = send_some(sock, to_door); n > 0) {
        to_door.erase(0, static_cast<size_t>(n));
        busy = true;
      } else if (n < 0) {
        to_door.clear();
      }
    }
    for (int i = 0; i < max_reads && recv(sock, buf, sizeof(buf), 0) > 0; i++) {
      busy = true;
    }
    if (!busy) {
      wwiv::os::sleep_for(std::chrono::milliseconds(50));
    }
  }
}

pump_socket_result_t ExecSocket::pump_socket_wwivfoss(EXEC_SOCKET_HANDLE hProcess, SOCKET sock,
                                                      wwiv::common::RemoteIO& io) {
  using clock = std::chrono::steady_clock;
  const auto& opts = wwivfoss_.value();

  // Raise DTR first: after a hangup WWIVFOSS keeps the UART in loopback
  // until DTR comes back up, and a resident copy can't otherwise tell a new
  // connection has started.
  auto to_door = wwivfoss_line_state(WWIVFOSS_LINE_UP);
  auto last_sent = clock::now();
  auto last_process_check = clock::now();

  // Also decides, in stream order, when a DTR drop is a hangup.
  WWIVFossDecoder decoder;
  // Once the door has dropped DTR: when it's due to exit.
  std::optional<clock::time_point> door_hangup_deadline;
  char buf[pump_buffer_size];

  auto door_gone = [&](const char* why) {
    VLOG(1) << "Exiting pump_socket: door socket " << why;
    return wait_for_exit(hProcess, sock, to_door, opts.socket_closed_grace)
               ? pump_socket_result_t::process_exit
               : pump_socket_result_t::socket_error;
  };

  while (!stop_.load()) {
    bool busy = false;

    for (int i = 0; i < max_reads_per_pass; i++) {
      const auto num_read = recv(sock, buf, sizeof(buf), 0);
      if (num_read < 0 && would_block()) {
        break;
      }
      if (num_read <= 0) {
        return door_gone(num_read == 0 ? "closed." : "failed.");
      }
      busy = true;
      if (const auto data = decoder.decode(buf, static_cast<size_t>(num_read)); !data.empty()) {
        io.write(data.data(), static_cast<unsigned int>(data.size()));
      }
      if (decoder.hung_up() && !door_hangup_deadline) {
        VLOG(1) << "Door lowered DTR; returning caller to the BBS.";
        door_hangup_deadline = clock::now() + opts.door_hangup_grace;
      }
    }

    if (!io.connected()) {
      VLOG(1) << "Exiting pump_socket: Caller Hung up; lowering DTR to the door.";
      to_door += wwivfoss_line_state(WWIVFOSS_LINE_RTS);
      return wait_for_exit(hProcess, sock, to_door, opts.caller_hangup_grace)
                 ? pump_socket_result_t::process_exit
                 : pump_socket_result_t::socket_error;
    }

    // Once the door has hung up nothing more is queued, so keep draining.
    for (int i = 0; i < max_reads_per_pass &&
                    (door_hangup_deadline || to_door.size() < max_queued) && io.incoming();
         i++) {
      const auto num_read = io.read(buf, sizeof(buf));
      if (num_read == 0) {
        break;
      }
      busy = true;
      // Keys typed while the door has DTR low are dropped so they don't run
      // as BBS commands once the caller is back.
      if (!door_hangup_deadline) {
        to_door += wwivfoss_escape(buf, num_read);
      }
    }

    // Any bytes reset WWIVFOSS's -H timer, so only send FF 03 when idle.
    // Not after the door has hung up: FF 03 would tell it a caller is back.
    if (opts.heartbeat.count() > 0 && !door_hangup_deadline && to_door.empty() &&
        clock::now() - last_sent >= opts.heartbeat) {
      to_door = wwivfoss_line_state(WWIVFOSS_LINE_UP);
    }

    if (!to_door.empty()) {
      const auto n = send_some(sock, to_door);
      if (n < 0) {
        return door_gone("write failed.");
      }
      if (n > 0) {
        to_door.erase(0, static_cast<size_t>(n));
        last_sent = clock::now();
        busy = true;
      }
    }

    if (door_hangup_deadline || clock::now() - last_process_check >= std::chrono::seconds(1)) {
      last_process_check = clock::now();
      if (!process_still_active(hProcess)) {
        drain_door_output(sock, buf, sizeof(buf), [&](const char* data, size_t n) {
          if (const auto out = decoder.decode(data, n); !out.empty()) {
            io.write(out.data(), static_cast<unsigned int>(out.size()));
          }
        });
        return pump_socket_result_t::process_exit;
      }
    }
    if (door_hangup_deadline && clock::now() >= door_hangup_deadline.value()) {
      LOG(INFO) << "Door lowered DTR but did not exit; terminating it.";
      return pump_socket_result_t::socket_error;
    }
    if (!busy) {
      // With nothing queued, wake as soon as the door sends anything;
      // otherwise retry the send shortly. Either way the caller's keys wait
      // at most idle_wait (#1736).
      if (to_door.empty()) {
        wait_readable(sock, idle_wait);
      } else {
        wwiv::os::sleep_for(idle_wait);
      }
    }
  }
  return pump_socket_result_t::process_exit;
}

bool ExecSocket::stop_pump() { 
  stop_.store(true); 
  return true;
}

} // namespace wwiv::bbs
