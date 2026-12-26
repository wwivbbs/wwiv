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
#include "wwivd/irc_session.h"

#include "core/log.h"
#include "core/strings.h"
#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>
#include <utility>

using namespace std::chrono_literals;
using namespace wwiv::strings;

namespace wwiv::wwivd {

namespace {

// A line is at most 512 bytes with its line ending, including the prefix that
// the server adds (:nick!user@host) when it passes it on.
constexpr std::size_t MAX_LINE = 512;
constexpr std::size_t MAX_PREFIX = 120;

// Lines waiting to be sent. With more than this they'd be minutes late.
constexpr std::size_t MAX_CHAT_OUT = 50;
constexpr std::size_t MAX_NICKS = 1000;
constexpr int MAX_NICK_ATTEMPTS = 4;

constexpr auto REGISTER_TIMEOUT = 60s;
constexpr auto REJOIN_DELAY = 60s;
constexpr auto NICK_RETRY = 60s;
constexpr auto PING_AFTER = 120s;
constexpr auto PING_TIMEOUT = 240s;

constexpr char CTCP = 0x01;

// As IRC does: {}|^ are the lowercase of []\~.
std::string irc_lower(std::string_view s) {
  std::string out{s};
  for (auto& c : out) {
    switch (c) {
    case '[': c = '{'; break;
    case ']': c = '}'; break;
    case '\\': c = '|'; break;
    case '~': c = '^'; break;
    default:
      if (c >= 'A' && c <= 'Z') {
        c = static_cast<char>(c - 'A' + 'a');
      }
    }
  }
  return out;
}

// A numeric reply that says something failed.
bool is_error_reply(const std::string& command) {
  return command.size() == 3 && (command[0] == '4' || command[0] == '5');
}

// For one parameter in the middle of a line.
std::string one_word(const std::string& s) {
  std::string out;
  for (const auto c : s) {
    if (static_cast<unsigned char>(c) > 32 && c != 127) {
      out.push_back(c);
    }
  }
  return out;
}

} // namespace

irc_message_t parse_irc_message(std::string_view line) {
  irc_message_t m;
  const auto next_word = [&line] {
    line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
    const auto end = std::min(line.find(' '), line.size());
    std::string word{line.substr(0, end)};
    line.remove_prefix(end);
    return word;
  };
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
    line.remove_suffix(1);
  }
  if (line.starts_with('@')) {
    // IRCv3 tags, which we don't ask for.
    next_word();
    line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
  }
  if (line.starts_with(':')) {
    const auto prefix = next_word().substr(1);
    m.nick = prefix.substr(0, prefix.find_first_of("!@"));
  }
  m.command = ToStringUpperCase(next_word());
  while (true) {
    line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
    if (line.empty()) {
      return m;
    }
    if (line.front() == ':') {
      m.params.emplace_back(line.substr(1));
      return m;
    }
    m.params.push_back(next_word());
  }
}

bool irc_equals(std::string_view a, std::string_view b) { return irc_lower(a) == irc_lower(b); }

std::vector<std::string> split_irc_text(const std::string& text, std::size_t max_bytes) {
  std::vector<std::string> out;
  std::string_view rest{text};
  // The longest character is 4 bytes.
  max_bytes = std::max<std::size_t>(max_bytes, 4);
  while (rest.size() > max_bytes) {
    auto end = max_bytes;
    // Back up to the start of a character.
    while (end > max_bytes - 4 && (static_cast<unsigned char>(rest[end]) & 0xC0) == 0x80) {
      --end;
    }
    if (end == max_bytes - 4) {
      // No character is that long, so this isn't UTF-8. Any place will do.
      end = max_bytes;
    }
    // Leave the space out, unless that makes for a very short piece.
    if (const auto space = rest.rfind(' ', end);
        space != std::string_view::npos && space > max_bytes / 2) {
      out.emplace_back(rest.substr(0, space));
      rest.remove_prefix(space + 1);
      continue;
    }
    out.emplace_back(rest.substr(0, end));
    rest.remove_prefix(end);
  }
  if (!rest.empty()) {
    out.emplace_back(rest);
  }
  return out;
}

bool RateLimiter::allow(clock::time_point now) {
  const auto full_at = std::max(full_at_, now) + interval_;
  if (full_at - now > burst_ * interval_) {
    return false;
  }
  full_at_ = full_at;
  return true;
}

IrcSession::IrcSession(const sdk::irc_bridge_config_t& config, std::string real_name,
                       clock::time_point now)
    : config_(config), nick_(one_word(config.nick)), started_(now), last_received_(now),
      next_join_(now), limiter_(5, 2s) {
  if (!config_.password.empty()) {
    send(StrCat("PASS :", config_.password));
  }
  send(StrCat("NICK ", nick_));
  send(StrCat("USER ", nick_, " 0 * :", real_name));
}

void IrcSession::send(const std::string& line) {
  // A line break in here would start another command.
  std::string clean;
  std::ranges::copy_if(line, std::back_inserter(clean),
                       [](char c) { return c != '\r' && c != '\n' && c != '\0'; });
  urgent_.push_back(clean);
}

void IrcSession::join(clock::time_point now) {
  send(StrCat("JOIN ", one_word(config_.irc_channel)));
  next_join_ = now + REJOIN_DELAY;
}

void IrcSession::left_channel(const std::string& why, clock::time_point now) {
  LOG(WARNING) << "IRC: not in " << config_.irc_channel << ": " << why;
  joined_ = false;
  nicks_.clear();
  chat_out_.clear();
  next_join_ = now + REJOIN_DELAY;
}

void IrcSession::add_nick(const std::string& nick) {
  if (!nick.empty() && !is_me(nick) && nicks_.size() < MAX_NICKS) {
    nicks_[irc_lower(nick)] = nick;
  }
}

void IrcSession::remove_nick(const std::string& nick) { nicks_.erase(irc_lower(nick)); }

bool IrcSession::is_channel(const std::string& s) const {
  return irc_equals(s, one_word(config_.irc_channel));
}

void IrcSession::receive(std::string_view line, clock::time_point now) {
  last_received_ = now;
  ping_sent_ = false;
  const auto m = parse_irc_message(line);
  const auto& c = m.command;
  if (c == "PING") {
    send(StrCat("PONG :", m.param(0)));
  } else if (c == "ERROR") {
    error_ = StrCat("the server closed the connection: ", m.param(0));
  } else if (c == "001") {
    registered_ = true;
    // The server may have cut it short.
    if (!m.param(0).empty()) {
      nick_ = m.param(0);
    }
    LOG(INFO) << "IRC: logged on as " << nick_;
    if (nick_attempts_ > 0) {
      // It's often our own last connection that has it, until the server
      // notices that it's gone.
      LOG(INFO) << "IRC: the nickname " << config_.nick << " is in use; will try it again.";
      wants_nick_ = true;
      next_nick_ = now + NICK_RETRY;
    }
    join(now);
  } else if (is_error_reply(c) && !joined_ && is_channel(m.param(1))) {
    // There are many reasons, and servers have added their own.
    left_channel(m.param(m.params.size() - 1), now);
  } else if (c == "433" || c == "436" || c == "437") {
    if (registered_) {
      return;
    }
    if (++nick_attempts_ >= MAX_NICK_ATTEMPTS) {
      error_ = StrCat("the nickname ", config_.nick, " is in use");
      return;
    }
    nick_.push_back('_');
    send(StrCat("NICK ", nick_));
  } else if (c == "432" && !registered_) {
    error_ = StrCat("the server doesn't allow the nickname ", nick_);
  } else if (c == "464" || c == "465") {
    error_ = StrCat("the server refused the connection: ", m.param(m.params.size() - 1));
  } else if (c == "JOIN") {
    if (!is_channel(m.param(0))) {
      return;
    }
    if (is_me(m.nick)) {
      LOG(INFO) << "IRC: joined " << config_.irc_channel;
      joined_ = true;
      nicks_.clear();
    } else {
      add_nick(m.nick);
    }
  } else if (c == "353") {
    // me, the kind of channel, the channel and the names
    if (!is_channel(m.param(2))) {
      return;
    }
    for (const auto& name : SplitString(m.param(3), " ")) {
      // Without the prefix that says who's an operator and such.
      const auto start = name.find_first_not_of("~&@%+!");
      if (start != std::string::npos) {
        add_nick(name.substr(start));
      }
    }
  } else if (c == "PART" || c == "KICK") {
    if (!is_channel(m.param(0))) {
      return;
    }
    const auto who = c == "PART" ? m.nick : m.param(1);
    if (is_me(who)) {
      left_channel(c == "PART" ? "we left" : StrCat("kicked by ", m.nick), now);
    } else {
      remove_nick(who);
    }
  } else if (c == "QUIT") {
    remove_nick(m.nick);
  } else if (c == "NICK") {
    if (is_me(m.nick)) {
      nick_ = m.param(0);
      // Either it's the one we want, or someone gave us another one.
      wants_nick_ = false;
      LOG(INFO) << "IRC: the nickname is now " << nick_;
    } else if (nicks_.contains(irc_lower(m.nick))) {
      remove_nick(m.nick);
      add_nick(m.param(0));
    }
  } else if (c == "PRIVMSG") {
    // Not NOTICE, since those are for what programs say. Nobody on the BBS
    // can answer a private message.
    if (!joined_ || !is_channel(m.param(0)) || is_me(m.nick)) {
      return;
    }
    auto text = m.param(1);
    auto action = false;
    if (text.starts_with(CTCP)) {
      const std::string prefix = StrCat(std::string(1, CTCP), "ACTION ");
      if (!text.starts_with(prefix)) {
        return;
      }
      text = text.substr(prefix.size());
      if (text.ends_with(CTCP)) {
        text.pop_back();
      }
      action = true;
    }
    if (!text.empty()) {
      chat_in_.push_back({m.nick, text, action});
    }
  }
}

void IrcSession::say(const sdk::irc_line_t& line) {
  if (!joined_) {
    return;
  }
  const auto start = StrCat("PRIVMSG ", one_word(config_.irc_channel), " :", line.prefix);
  constexpr auto MAX_BYTES = MAX_LINE - MAX_PREFIX - 2;
  const auto room = start.size() < MAX_BYTES ? MAX_BYTES - start.size() : 0;
  for (const auto& piece : split_irc_text(line.text, room)) {
    if (chat_out_.size() >= MAX_CHAT_OUT) {
      if (!dropping_) {
        dropping_ = true;
        LOG(WARNING) << "IRC: too much to send; not sending all of it.";
      }
      return;
    }
    dropping_ = false;
    std::string clean;
    std::ranges::copy_if(StrCat(start, piece), std::back_inserter(clean),
                         [](char c) { return static_cast<unsigned char>(c) >= 32 && c != 127; });
    chat_out_.push_back(clean);
  }
}

void IrcSession::tick(clock::time_point now) {
  if (!registered_) {
    if (now - started_ > REGISTER_TIMEOUT) {
      error_ = "the server didn't let us log on in time";
    }
    return;
  }
  if (now - last_received_ > PING_TIMEOUT) {
    error_ = "the server stopped responding";
    return;
  }
  if (now - last_received_ > PING_AFTER && !ping_sent_) {
    ping_sent_ = true;
    send("PING :wwiv");
  }
  if (!joined_ && now >= next_join_) {
    join(now);
  }
  if (wants_nick_ && now >= next_nick_) {
    send(StrCat("NICK ", one_word(config_.nick)));
    next_nick_ = now + NICK_RETRY;
  }
}

std::vector<std::string> IrcSession::take_output(clock::time_point now) {
  std::vector<std::string> out(urgent_.begin(), urgent_.end());
  urgent_.clear();
  while (!chat_out_.empty() && limiter_.allow(now)) {
    out.push_back(chat_out_.front());
    chat_out_.pop_front();
  }
  return out;
}

std::vector<irc_chat_line_t> IrcSession::take_chat() { return std::exchange(chat_in_, {}); }

std::vector<std::string> IrcSession::nicks() const {
  std::vector<std::string> out;
  for (const auto& [_, nick] : nicks_) {
    out.push_back(nick);
  }
  return out;
}

} // namespace wwiv::wwivd
