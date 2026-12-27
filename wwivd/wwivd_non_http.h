/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2017-2022, WWIV Software Services             */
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
#ifndef INCLUDED_WWIVD_WWIVD_NON_HTTP_H
#define INCLUDED_WWIVD_WWIVD_NON_HTTP_H

#include "core/socket_connection.h"
#include "sdk/wwivd_config.h"
#include "wwivd/connection_data.h"
#include "wwivd/node_manager.h"
#include "wwivd/sessions.h"
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wwiv::wwivd {

std::string to_string(const wwiv::sdk::wwivd_matrix_entry_t& e);
std::string to_string(const std::vector<wwiv::sdk::wwivd_matrix_entry_t>& elements);
std::filesystem::path node_file(const wwiv::sdk::Config& config, ConnectionType ct,
                                int node_number);
/**
 * Removes the nodeinuse files left by an earlier wwivd, except for nodes
 * whose process is still running (wwivd was killed, but the BBS wasn't):
 * nodes keeps those until they exit.
 */
void CheckNodeSemaphores(const wwiv::sdk::Config& config, NodeManager& nodes);
std::string CreateCommandLine(const std::string& tmpl, std::map<char, std::string> params);
/**
 * Returns the ANSI sequence to change from color current to c (or nothing
 * when ansi is false), and sets current to c. Each caller has their own
 * current color.
 */
std::string Color(int c, bool ansi, int& current);

/**
 * The BBS on the matrix logon menu for key (any case), or nullopt. A BBS
 * that requires ANSI isn't shown to callers without ANSI, so its key
 * doesn't select it for them either.
 */
[[nodiscard]] std::optional<sdk::wwivd_matrix_entry_t>
MatrixEntryForKey(const std::vector<sdk::wwivd_matrix_entry_t>& bbses, char key, bool ansi);

/**
 * Asks the terminal where its cursor is, and returns true if it answers as
 * an ANSI terminal would (ESC [ row ; col R). The answer is read in full, so
 * none of it is left for later reads. When announce is set, says what it's
 * doing and what it found.
 */
bool DetectAnsi(core::SocketConnection& conn, bool announce,
                std::chrono::milliseconds timeout = std::chrono::seconds(3));

/** A screen file ready to send: cut at the SAUCE marker (^Z), and LF as CRLF. */
[[nodiscard]] std::string ScreenText(const std::string& contents);

/**
 * The screen gfiles_dir/NAME.ans for ANSI callers (if there is one), else
 * NAME.msg with its color codes (heart, pipe and ANSI) removed, ready to
 * send (see ScreenText). Empty if name is, or neither file is there.
 */
[[nodiscard]] std::string LoadScreen(const std::filesystem::path& gfiles_dir,
                                     const std::string& name, bool ansi);

/** The fake mailer's screens, read from gfiles. Empty means none. */
struct mailer_screens_t {
  /** Shown in place of the built-in prompt. */
  std::string prompt;
  /** Shown in place of the countdown, by seconds left. */
  std::map<int, std::string> frames;
  /** Shown when time runs out. */
  std::string expired;
};

/** Reads the screens named by b.mailer_filename. Frames are only for ANSI callers. */
[[nodiscard]] mailer_screens_t LoadMailerScreens(const std::filesystem::path& gfiles_dir,
                                                 const sdk::wwivd_blocking_t& b, bool ansi);

/** What to send for one tick of the countdown, with seconds_left to go. */
[[nodiscard]] std::string MailerCountdown(const sdk::wwivd_blocking_t& b, bool ansi,
                                          int seconds_left);

/**
 * Shows the fake mailer prompt and counts down b.mailer_seconds. Returns
 * true if the caller pressed ESC twice in time, false on timeout or hangup, or
 * once closing returns true.
 */
bool RunMailerPrompt(core::SocketConnection& conn, const sdk::wwivd_blocking_t& b, bool ansi,
                     const mailer_screens_t& screens, const std::function<bool()>& closing = {});

/**
 * Shows screen (the matrix_filename screen, if any), then the matrix logon
 * menu of bbses, and returns the one the caller picks. nullopt if they quit
 * or don't pick one in three tries, or once closing returns true.
 */
std::optional<sdk::wwivd_matrix_entry_t>
RunMatrixMenu(core::SocketConnection& conn, const std::vector<sdk::wwivd_matrix_entry_t>& bbses,
              bool ansi, const std::string& screen,
              const std::function<bool()>& closing = {});

class ConnectionHandler {
public:
  enum class BlockedConnectionAction { ALLOW, DENY };
  enum class MailerModeResult { ALLOW, DENY };

  struct BlockedConnectionResult {
    BlockedConnectionResult(const BlockedConnectionAction& a, std::string r)
        : action(a), remote_peer(std::move(r)) {}
    BlockedConnectionAction action{BlockedConnectionAction::ALLOW};
    std::string remote_peer;
  };

  ConnectionHandler() = delete;
  /** Takes ownership of the accepted client socket. */
  ConnectionHandler(ConnectionData d, wwiv::core::accepted_socket_t a);

  void HandleConnection();
  void HandleBinkPConnection();

private:
  MailerModeResult DoMailerMode();
  [[nodiscard]] bool shutting_down() const;
  /** Tells the caller and returns true if wwivd is shutting down. */
  bool RefuseIfShuttingDown(core::SocketConnection& conn, const std::string& peer);
  BlockedConnectionResult CheckForBlockedConnection();
  /** Returns the BBS the caller picked, or nullopt if they quit or timed out. */
  std::optional<wwiv::sdk::wwivd_matrix_entry_t> DoMatrixLogon(const wwiv::sdk::wwivd_config_t& c);
  ConnectionData data;
  /**
   * The caller's socket. This is the only owner: it is either moved into
   * the child launch (which closes it once the child has its own copy), or
   * closed when the handler is destroyed. While wwivd reads and writes it,
   * shutdown can hang it up.
   */
  WatchedSocket sock_;
  int port_{0};
  /** Whether the caller has ANSI, once it has been checked. */
  std::optional<bool> ansi_;
};

} // namespace

#endif
