/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2026, WWIV Software Services                  */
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
#include "wwivd/proxy.h"

#include "core/log.h"
#include "core/net.h"
#include "core/socket_connection.h"
#include "core/socket_exceptions.h"
#include "core/stl.h"
#include "core/strings.h"
#include <charconv>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wwiv::wwivd {

using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::stl;
using namespace wwiv::strings;

static constexpr std::string_view kTelnet = "@telnet:";
static constexpr std::string_view kRlogin = "@rlogin:";

// Telnet commands (RFC 854) and options.
static constexpr char SE = '\xF0';
static constexpr char SB = '\xFA';
static constexpr char WILL = '\xFB';
static constexpr char WONT = '\xFC';
static constexpr char DO = '\xFD';
static constexpr char DONT = '\xFE';
static constexpr char IAC = '\xFF';
static constexpr char OPT_BINARY = 0;
static constexpr char OPT_ECHO = 1;
static constexpr char OPT_SUPPRESS_GA = 3;

bool IsProxyCommand(const std::string& cmd) {
  return cmd.starts_with(kTelnet) || cmd.starts_with(kRlogin);
}

static std::optional<int> ParsePort(std::string_view s) {
  auto port = 0;
  const auto* end = s.data() + s.size();
  const auto [p, ec] = std::from_chars(s.data(), end, port);
  if (ec != std::errc{} || p != end || port < 1 || port > 65535) {
    return std::nullopt;
  }
  return port;
}

std::optional<proxy_target_t> ParseProxyTarget(const std::string& cmd) {
  if (!IsProxyCommand(cmd)) {
    return std::nullopt;
  }
  proxy_target_t t;
  t.protocol = cmd.starts_with(kRlogin) ? proxy_protocol_t::rlogin : proxy_protocol_t::telnet;
  t.port = t.protocol == proxy_protocol_t::rlogin ? 513 : 23;
  // Both prefixes are the same length.
  static_assert(kTelnet.size() == kRlogin.size());
  auto rest = StringTrim(cmd.substr(kTelnet.size()));

  if (t.protocol == proxy_protocol_t::rlogin) {
    if (const auto at = rest.rfind('@'); at != std::string::npos) {
      t.user = rest.substr(0, at);
      rest = rest.substr(at + 1);
    }
  }

  std::optional<std::string> port;
  if (rest.starts_with('[')) {
    const auto end = rest.find(']');
    if (end == std::string::npos) {
      return std::nullopt;
    }
    t.host = rest.substr(1, end - 1);
    if (const auto after = rest.substr(end + 1); !after.empty()) {
      if (after.front() != ':') {
        return std::nullopt;
      }
      port = after.substr(1);
    }
  } else if (const auto colon = rest.find(':');
             colon != std::string::npos && rest.find(':', colon + 1) == std::string::npos) {
    t.host = rest.substr(0, colon);
    port = rest.substr(colon + 1);
  } else {
    // A host name, or an IPv6 address without a port.
    t.host = rest;
  }
  if (port) {
    const auto p = ParsePort(*port);
    if (!p) {
      return std::nullopt;
    }
    t.port = *p;
  }
  if (t.host.empty()) {
    return std::nullopt;
  }
  return t;
}

std::string RloginHandshake(const std::string& user) {
  // An empty string, the user's name here, their name there, and the terminal.
  std::string s(1, '\0');
  for (const auto& field : {user, user, std::string("ansi/115200")}) {
    s += field;
    s.push_back('\0');
  }
  return s;
}

std::string TelnetToRaw::Start() {
  return {IAC, WILL, OPT_ECHO, IAC, WILL, OPT_SUPPRESS_GA, IAC, WILL, OPT_BINARY,
          IAC, DO,   OPT_BINARY};
}

TelnetToRaw::result_t TelnetToRaw::FromCaller(std::string_view in) {
  result_t out;
  const auto add = [&](char c) {
    const auto after_cr = std::exchange(after_cr_, false);
    if (after_cr && (c == '\n' || c == '\0')) {
      return;
    }
    out.data.push_back(c);
    after_cr_ = c == '\r' && !binary_;
  };
  for (const auto c : in) {
    switch (state_) {
    case state_t::data:
      if (c == IAC) {
        state_ = state_t::iac;
      } else {
        add(c);
      }
      break;
    case state_t::iac:
      state_ = state_t::data;
      if (c == IAC) {
        add(c);
      } else if (c == SB) {
        state_ = state_t::sub;
      } else if (c == WILL || c == WONT || c == DO || c == DONT) {
        command_ = c;
        state_ = state_t::option;
      }
      // The other commands have no data, and nothing to do here.
      break;
    case state_t::option:
      state_ = state_t::data;
      if (c == OPT_BINARY && (command_ == WILL || command_ == WONT)) {
        // The answer to our DO.
        binary_ = command_ == WILL;
        after_cr_ = false;
      } else if (command_ == WILL) {
        out.reply += {IAC, DONT, c};
      } else if (command_ == DO && c != OPT_BINARY && c != OPT_ECHO && c != OPT_SUPPRESS_GA) {
        out.reply += {IAC, WONT, c};
      }
      break;
    case state_t::sub:
      if (c == IAC) {
        state_ = state_t::sub_iac;
      }
      break;
    case state_t::sub_iac:
      state_ = c == SE ? state_t::data : state_t::sub;
      break;
    }
  }
  return out;
}

std::string TelnetToRaw::ToCaller(std::string_view in) {
  std::string out;
  out.reserve(in.size());
  for (const auto c : in) {
    out.push_back(c);
    if (c == IAC) {
      out.push_back(IAC);
    }
  }
  return out;
}

static bool SendAll(SOCKET sock, const std::string& s) {
  return core::SendAll(sock, s.data(), size_int(s));
}

/** Copies data both ways until either side closes. */
static void ProxyLoop(SOCKET sock, SOCKET out, bool rlogin) {
  TelnetToRaw telnet;
  // The rlogin server first sends a zero byte, which isn't for the caller.
  auto rlogin_started = !rlogin;
  const SOCKET socks[]{sock, out};
  char data[4096];
  while (true) {
    const auto ready = WaitForInput(socks, 5s);
    if (!ready) {
      return;
    }

    if (contains(*ready, out)) {
      const auto num_read = recv(out, data, sizeof(data), 0);
      if (num_read <= 0) {
        LOG(INFO) << "Remote session closed; read returned " << num_read;
        return;
      }
      std::string_view s(data, num_read);
      if (!rlogin_started) {
        rlogin_started = true;
        if (s.front() == '\0') {
          s.remove_prefix(1);
        }
      }
      if (!SendAll(sock, rlogin ? TelnetToRaw::ToCaller(s) : std::string(s))) {
        VLOG(1) << "proxy: write to the caller failed";
        return;
      }
    }

    if (contains(*ready, sock)) {
      const auto num_read = recv(sock, data, sizeof(data), 0);
      if (num_read <= 0) {
        LOG(INFO) << "Caller closed the connection; read returned " << num_read;
        return;
      }
      const std::string_view s(data, num_read);
      auto r = rlogin ? telnet.FromCaller(s) : TelnetToRaw::result_t{std::string(s), {}};
      if (!SendAll(sock, r.reply) || !SendAll(out, r.data)) {
        VLOG(1) << "proxy: write failed";
        return;
      }
    }
  }
}

bool RunProxy(const std::string& cmd, SOCKET sock, bool ssh) {
  LOG(INFO) << "Proxy: " << cmd;
  const auto tell_caller = [&](const std::string& s) {
    if (!ssh) {
      // The call is over either way.
      (void)SendAll(sock, StrCat("\r\n", s, "\r\n"));
    }
  };
  const auto target = ParseProxyTarget(cmd);
  if (!target) {
    LOG(ERROR) << "Not a valid proxy command: " << cmd;
    tell_caller("This system isn't set up correctly. Please tell the SysOp.");
    return false;
  }
  const auto rlogin = target->protocol == proxy_protocol_t::rlogin;
  if (rlogin && ssh) {
    LOG(ERROR) << "@rlogin: doesn't work as an SSH command: " << cmd;
    return false;
  }
  std::unique_ptr<SocketConnection> out;
  try {
    out = Connect(target->host, target->port);
  } catch (const socket_error& e) {
    LOG(ERROR) << "Unable to connect to: " << target->host << "; port: " << target->port << "; "
               << e.what();
    tell_caller("Unable to connect. Please try again later.");
    return false;
  }
  SetBlockingMode(out->socket());
  if (rlogin && (!SendAll(out->socket(), RloginHandshake(target->user)) ||
                 !SendAll(sock, TelnetToRaw::Start()))) {
    return false;
  }
  ProxyLoop(sock, out->socket(), rlogin);
  return true;
}

} // namespace wwiv::wwivd
