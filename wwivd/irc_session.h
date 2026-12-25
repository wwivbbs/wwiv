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
#ifndef INCLUDED_WWIVD_IRC_SESSION_H
#define INCLUDED_WWIVD_IRC_SESSION_H

#include "sdk/irc_bridge.h"
#include <chrono>
#include <cstddef>
#include <deque>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace wwiv::wwivd {

/** A line of the IRC protocol: [:prefix] command params... */
struct irc_message_t {
  /** The nickname (or server) it's from. */
  std::string nick;
  std::string command;
  std::vector<std::string> params;

  /** The parameter at i, or an empty string if there are fewer. */
  [[nodiscard]] std::string param(std::size_t i) const {
    return i < params.size() ? params[i] : std::string{};
  }
};

[[nodiscard]] irc_message_t parse_irc_message(std::string_view line);

/** Are two nicknames or channels the same on IRC? */
[[nodiscard]] bool irc_equals(std::string_view a, std::string_view b);

/**
 * Splits UTF-8 text into pieces of at most max_bytes, at spaces if it can and
 * never inside of a character.
 */
[[nodiscard]] std::vector<std::string> split_irc_text(const std::string& text,
                                                      std::size_t max_bytes);

/** Allows burst things at once, and then one more every interval. */
class RateLimiter final {
public:
  using clock = std::chrono::steady_clock;
  RateLimiter(int burst, clock::duration interval) : burst_(burst), interval_(interval) {}
  /** Returns true, and counts it, if one more is allowed now. */
  bool allow(clock::time_point now);

private:
  const int burst_;
  const clock::duration interval_;
  // When all of the burst is allowed again.
  clock::time_point full_at_{};
};

/** Something said in the channel. */
struct irc_chat_line_t {
  std::string nick;
  std::string text;
  /** An action, like "/me waves". */
  bool action{false};
};

/**
 * The state of one connection to an IRC server. It doesn't do any I/O: it's
 * given the lines from the server and the time, and says what to send.
 */
class IrcSession final {
public:
  using clock = std::chrono::steady_clock;

  IrcSession(const sdk::irc_bridge_config_t& config, std::string real_name, clock::time_point now);

  /** Handles a line from the server. */
  void receive(std::string_view line, clock::time_point now);
  /** Queues a line to say in the channel. Each message it takes starts with its prefix. */
  void say(const sdk::irc_line_t& line);
  /** Does what's due: pings, timeouts, and trying the channel or nickname again. */
  void tick(clock::time_point now);

  /** The lines, without line endings, that may be sent now. */
  [[nodiscard]] std::vector<std::string> take_output(clock::time_point now);
  /** What's been said in the channel since the last call. */
  [[nodiscard]] std::vector<irc_chat_line_t> take_chat();

  [[nodiscard]] bool joined() const noexcept { return joined_; }
  /** Why the connection should be closed, or empty if it shouldn't be. */
  [[nodiscard]] const std::string& error() const noexcept { return error_; }
  /** Who else is in the channel. */
  [[nodiscard]] std::vector<std::string> nicks() const;
  /** The nickname in use, which isn't the one in the config if that was taken. */
  [[nodiscard]] const std::string& nick() const noexcept { return nick_; }

private:
  void send(const std::string& line);
  void join(clock::time_point now);
  void left_channel(const std::string& why, clock::time_point now);
  void add_nick(const std::string& nick);
  void remove_nick(const std::string& nick);
  [[nodiscard]] bool is_channel(const std::string& s) const;
  [[nodiscard]] bool is_me(const std::string& s) const { return irc_equals(s, nick_); }

  const sdk::irc_bridge_config_t config_;
  std::string nick_;
  std::string error_;
  bool registered_{false};
  bool joined_{false};
  bool ping_sent_{false};
  // Is chat being dropped, since too much is waiting? Only the start of it is logged.
  bool dropping_{false};
  int nick_attempts_{0};
  clock::time_point started_;
  clock::time_point last_received_;
  // When to try joining, if that's not joined_.
  clock::time_point next_join_;
  // Was the nickname in the config taken? If so, when to try it again.
  bool wants_nick_{false};
  clock::time_point next_nick_;
  // By lowercase nickname.
  std::map<std::string, std::string> nicks_;
  // Answers to the server, which can't wait.
  std::deque<std::string> urgent_;
  std::deque<std::string> chat_out_;
  std::vector<irc_chat_line_t> chat_in_;
  RateLimiter limiter_;
};

} // namespace wwiv::wwivd

#endif
