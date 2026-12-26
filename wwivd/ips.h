/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2018-2022, WWIV Software Services             */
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
#ifndef INCLUDED_WWIVD_IPS_H
#define INCLUDED_WWIVD_IPS_H

#include "core/clock.h"
#include "sdk/wwivd_config.h"
#include <ctime>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace wwiv::wwivd {

using namespace wwiv::core;

/** One line of goodip.txt or badip.txt: an address, then maybe a comment. */
struct ip_line_t {
  std::string ip;
  /** What follows the '#', trimmed. Empty if there isn't one. */
  std::string comment;
};

/**
 * Parses a line of goodip.txt or badip.txt. The address ends at the first
 * space, tab or '#'. Returns nullopt for blank lines and comment lines.
 */
[[nodiscard]] std::optional<ip_line_t> ParseIpLine(const std::string& line);

/**
 * What an address counts as for blocking and connection limits: itself for
 * IPv4, and its /64 ("2001:db8:1:2::/64") for IPv6. A home or server usually
 * has a whole /64, so it could use a new address for every call.
 */
[[nodiscard]] std::string IpBlockKey(const std::string& ip);

/**
 * goodip.txt. Lines are IPv4 addresses, IPv6 addresses (in any form), or IPv6
 * /64 networks. Same for BadIp.
 */
class GoodIp {
public:
  explicit GoodIp(const std::filesystem::path& fn);
  explicit GoodIp(const std::vector<std::string>& lines);
  [[nodiscard]] bool IsAlwaysAllowed(const std::string& ip) const;

private:
  std::unordered_set<std::string> ips_;
};

/** badip.txt. Every connection thread checks it, and AutoBlocker adds to it. */
class BadIp {
public:
  BadIp(const std::filesystem::path& fn, Clock& clock);
  [[nodiscard]] bool IsBlocked(const std::string& ip) const;
  /** Blocks ip and appends it to badip.txt. */
  bool Block(const std::string& ip);

private:
  const std::filesystem::path fn_;
  // Guards ips_ and appending to fn_.
  mutable std::shared_mutex mu_;
  std::unordered_set<std::string> ips_;
  Clock& clock_;
};

struct auto_blocked_entry_t {
  int count{0};
  /**
   * When the block ends. 0 means never: every block step has been used and
   * badip.txt is turned off, so the block can't move there.
   */
  time_t expiration{0};
};

/**
 * Blocks addresses (see IpBlockKey) that connect too often. Connection threads call it at
 * the same time, and the /blocking endpoint reads it, so every public
 * method takes mu_.
 */
class AutoBlocker final {
public:
  AutoBlocker(std::shared_ptr<BadIp> bip, sdk::wwivd_blocking_t b, std::filesystem::path datadir, Clock& clock);
  ~AutoBlocker();
  void escalate_block(const std::string& ip);
  bool Connection(const std::string& address);
  bool Save();

  /** A copy, since connection threads keep changing it. */
  [[nodiscard]] std::map<std::string, std::multiset<time_t>> recent_sessions() const;
  /** A copy, since connection threads keep changing it. */
  [[nodiscard]] std::map<std::string, auto_blocked_entry_t> auto_blocked() const;

  [[nodiscard]] bool blocked(const std::string& ip) const;

private:
  // These expect mu_ to be held, and ip to be an IpBlockKey.
  void escalate_block_locked(const std::string& ip);
  bool save_locked();
  [[nodiscard]] bool blocked_locked(const std::string& ip) const;
  bool Load();
  std::shared_ptr<BadIp> bip_;
  sdk::wwivd_blocking_t b_;
  std::filesystem::path datadir_;
  std::map<std::string, std::multiset<time_t>> sessions_;
  // When sessions_ was last cleared of addresses with no recent connections.
  time_t last_sweep_{0};
  std::map<std::string, auto_blocked_entry_t> auto_blocked_;
  Clock& clock_;
  // Lock order: mu_, then BadIp's lock (escalate_block_locked calls
  // bip_->Block). BadIp must never call back into AutoBlocker.
  mutable std::mutex mu_;
};

} // namespace

#endif
