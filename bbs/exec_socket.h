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
#ifndef INCLUDED_BBS_EXEC_SOCKET_H
#define INCLUDED_BBS_EXEC_SOCKET_H

#include <atomic>
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include "common/remote_io.h"
#include "core/net.h"

#if defined(__unix__)
#include <sys/types.h>
#endif

struct sockaddr;

namespace wwiv::bbs {

enum class exec_socket_type_t { port, unix_domain };

enum class pump_socket_result_t { process_exit, socket_error };

#ifdef _WIN32
typedef void* EXEC_SOCKET_HANDLE;
#else 
typedef pid_t EXEC_SOCKET_HANDLE;
#endif

/** Options for doors run under WWIVFOSS -E (in-band line control). */
struct wwivfoss_options_t {
  // Interval between FF 03 heartbeats sent to the door; 0 disables them.
  std::chrono::seconds heartbeat{10};
  // How long a door that lowered DTR has to exit before it's killed. The
  // caller returns to the BBS either way.
  std::chrono::milliseconds door_hangup_grace{3000};
  // How long the door has to exit after the caller hangs up (and WWIV sends
  // DTR low) before it's killed.
  std::chrono::milliseconds caller_hangup_grace{10000};
  // How long the door has to exit after its socket closes or fails. Longer
  // than door_hangup_grace: a door may still be writing drop or score files.
  std::chrono::milliseconds socket_closed_grace{10000};
};

class ExecSocket final {
public:
  ExecSocket(const std::filesystem::path& dir)
      : ExecSocket(dir, 0, exec_socket_type_t::unix_domain) {}
  ExecSocket(uint16_t port) : ExecSocket("", port, exec_socket_type_t::port) {}
  ~ExecSocket();
  std::optional<int> accept();

  [[nodiscard]] std::filesystem::path path() const;
  [[nodiscard]] int port() const noexcept { return port_; }
  [[nodiscard]] bool listening() const noexcept { return server_socket_ != -1; }

  /**
   * The numeric address the listening socket is bound to (e.g. "127.0.0.1"),
   * or empty if it isn't a port socket or the address can't be read.
   */
  [[nodiscard]] std::string listen_address() const;

  /** returns the value to use for %Z, which is either the UNIX path or the socket hostname:port */
  [[nodiscard]] std::string z() const;

  /** Handles pumping data between socket and remote IO */
  pump_socket_result_t pump_socket(EXEC_SOCKET_HANDLE hProcess, SOCKET sock, wwiv::common::RemoteIO& io);

  /**
   * Use WWIVFOSS in-band line control (WWIVFOSS -E) on the door socket:
   * FF bytes are escaped, line state from the door is decoded, the door is
   * told when the caller hangs up, and heartbeats are sent.
   */
  void enable_wwivfoss(const wwivfoss_options_t& options);

  /**
   * Without WWIVFOSS: how long the door has to exit after the caller hangs
   * up (its socket is shut down, so it sees the connection close) or after
   * it closes its socket, before pump_socket returns socket_error.
   */
  void set_exit_grace(std::chrono::milliseconds grace) { exit_grace_ = grace; }

  /**
   * Puts the caller's RemoteIO in binary mode while pumping (EFLAG_BINARY),
   * so NUL bytes and the like reach the door unchanged. File transfers
   * (Zmodem) need it; ordinary doors are better off without it, since many
   * telnet clients send Enter as CR NUL.
   */
  void set_binary(bool binary) { binary_ = binary; }

  bool stop_pump();
  static bool process_still_active(EXEC_SOCKET_HANDLE h);

  /**
   * Whether addr (len bytes long) is a loopback address: IPv4 127.0.0.0/8,
   * IPv6 ::1, or an IPv4-mapped IPv6 127.0.0.0/8 address.
   */
  [[nodiscard]] static bool is_loopback_address(const sockaddr* addr, socklen_t len);

private:
  pump_socket_result_t pump_socket_wwivfoss(EXEC_SOCKET_HANDLE hProcess, SOCKET sock,
                                            wwiv::common::RemoteIO& io);
  ExecSocket(const std::filesystem::path& dir, uint16_t port, exec_socket_type_t type);
  const std::filesystem::path dir_;
  exec_socket_type_t type_;
  std::filesystem::path unix_path_;
  SOCKET server_socket_{INVALID_SOCKET};
  SOCKET client_socket_{INVALID_SOCKET};
  int port_{0};
  std::atomic<bool> stop_;
  std::optional<wwivfoss_options_t> wwivfoss_;
  std::chrono::milliseconds exit_grace_{10000};
  bool binary_{false};
};

}

#endif
