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
#ifndef INCLUDED_WWIVD_PROXY_H
#define INCLUDED_WWIVD_PROXY_H

#include "core/net.h"
#include <optional>
#include <string>
#include <string_view>

namespace wwiv::wwivd {

enum class proxy_protocol_t { telnet, rlogin };

/** The other system a BBS entry sends its callers to. */
struct proxy_target_t {
  proxy_protocol_t protocol{proxy_protocol_t::telnet};
  std::string host;
  int port{0};
  /** rlogin: the user name to send, or empty to let the other system ask. */
  std::string user;
};

/** True if a BBS's telnet command is a proxy target (@telnet: or @rlogin:), not a program. */
[[nodiscard]] bool IsProxyCommand(const std::string& cmd);

/**
 * Parses "@telnet:HOST[:PORT]" or "@rlogin:[USER@]HOST[:PORT]". An IPv6 address
 * with a port goes in brackets ([::1]:23). The port is 23 for telnet and 513
 * for rlogin if it's left out. Returns nullopt if cmd isn't valid.
 */
[[nodiscard]] std::optional<proxy_target_t> ParseProxyTarget(const std::string& cmd);

/** What an rlogin client sends first (RFC 1282). */
[[nodiscard]] std::string RloginHandshake(const std::string& user);

/**
 * The telnet side of a call passed on over rlogin, which is plain 8 bit data:
 * the caller's telnet commands are answered here, not by the other system.
 */
class TelnetToRaw final {
public:
  /** What to send the caller first: we echo, character at a time, and 8 bit both ways. */
  [[nodiscard]] static std::string Start();

  struct result_t {
    /** For the other system. */
    std::string data;
    /** For the caller: answers to telnet commands. */
    std::string reply;
  };
  /** Handles the next bytes from the caller, which may end anywhere in a command. */
  [[nodiscard]] result_t FromCaller(std::string_view in);

  /** Data from the other system, as telnet sends it. */
  [[nodiscard]] static std::string ToCaller(std::string_view in);

private:
  enum class state_t { data, iac, option, sub, sub_iac };
  state_t state_{state_t::data};
  /** The command an option belongs to (WILL, WONT, DO or DONT). */
  char command_{0};
  /** The caller sends binary, so a CR is only a CR. */
  bool binary_{false};
  /** The last byte was a CR, and it's not binary: a LF or NUL after it is part of the Enter key. */
  bool after_cr_{false};
};

/**
 * Connects the caller on sock to cmd's target until either side closes. sock
 * isn't closed. ssh is set when the caller is using SSH and wwivd can't read
 * what they send: @telnet: then has to be an SSH server, and @rlogin: can't
 * work.
 */
bool RunProxy(const std::string& cmd, SOCKET sock, bool ssh);

} // namespace wwiv::wwivd

#endif
