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
#include "wwivd/ips.h"

#include "core/clock.h"
#include "core/datetime.h"
#include "core/ip_address.h"
#include "core/jsonfile.h"
#include "core/log.h"
#include "core/os.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "wwivd/connection_data.h"
#include <cereal/archives/json.hpp>
#include <cereal/types/memory.hpp>
#include <map>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace wwiv::wwivd {

using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;
using namespace wwiv::os;

std::optional<ip_line_t> ParseIpLine(const std::string& line) {
  const auto hash = line.find('#');
  const auto address = StringTrim(line.substr(0, hash));
  if (address.empty()) {
    return std::nullopt;
  }
  return ip_line_t{address.substr(0, address.find_first_of(" \t")),
                   hash == std::string::npos ? "" : StringTrim(line.substr(hash + 1))};
}

std::string IpBlockKey(const std::string& ip) {
  if (ip.find(':') == std::string::npos) {
    return ip;
  }
  const auto a = ip_address::from_string(ip);
  if (!a) {
    return ip;
  }
  return a->is_ipv4() ? a->to_string() : StrCat(a->network(64).to_string(), "/64");
}

/** An IPv6 address can be written in many ways: returns the one sockets give us. */
static std::string CanonicalIp(const std::string& ip) {
  if (ip.find(':') == std::string::npos) {
    return ip;
  }
  if (ip.ends_with("/64")) {
    return IpBlockKey(ip.substr(0, ip.size() - 3));
  }
  if (const auto a = ip_address::from_string(ip)) {
    return a->to_string();
  }
  LOG(WARNING) << "Ignoring '" << ip << "': not an address or an IPv6 /64 network.";
  return ip;
}

static std::unordered_set<std::string> ParseIps(const std::vector<std::string>& lines) {
  std::unordered_set<std::string> ips;
  for (const auto& line : lines) {
    if (const auto l = ParseIpLine(line)) {
      ips.insert(CanonicalIp(l->ip));
    }
  }
  return ips;
}

static bool ContainsIp(const std::unordered_set<std::string>& ips, const std::string& ip) {
  return ips.contains(ip) || ips.contains(IpBlockKey(ip));
}

static std::unordered_set<std::string> LoadIps(const std::filesystem::path& fn) {
  TextFile f(fn, "r");
  return f ? ParseIps(f.ReadFileIntoVector()) : std::unordered_set<std::string>{};
}

GoodIp::GoodIp(const std::vector<std::string>& lines) : ips_(ParseIps(lines)) {}

GoodIp::GoodIp(const std::filesystem::path& fn) : ips_(LoadIps(fn)) {}

bool GoodIp::IsAlwaysAllowed(const std::string& ip) const { return ContainsIp(ips_, ip); }

BadIp::BadIp(const std::filesystem::path& fn, Clock& clock)
    : fn_(fn), ips_(LoadIps(fn)), clock_(clock) {}

bool BadIp::IsBlocked(const std::string& ip) const {
  std::shared_lock lock(mu_);
  return ContainsIp(ips_, ip);
}

bool BadIp::Block(const std::string& ip) {
  std::unique_lock lock(mu_);
  ips_.emplace(ip);
  TextFile appender(fn_, "at");
  const auto now = clock_.Now();
  const auto written =
      appender.WriteLine(StrCat(ip, " # AutoBlocked by wwivd on: ", now.to_string("%FT%T")));
  return written > 0;
}

AutoBlocker::AutoBlocker(std::shared_ptr<BadIp> bip, wwivd_blocking_t b, std::filesystem::path datadir, Clock& clock)
    : bip_(std::move(bip)), b_(std::move(b)), datadir_(std::move(datadir)), clock_(clock) {
  if (b_.block_duration.empty()) {
    b_.block_duration.emplace_back("15m");
  }
  if (b_.block_duration.size() < 2) {
    b_.block_duration.emplace_back("1h");
  }
  if (b_.block_duration.size() < 3) {
    b_.block_duration.emplace_back("1d");
  }
  if (b_.block_duration.size() < 4) {
    b_.block_duration.emplace_back("30d");
  }
  auto modified = !Load();

  // Cleanup the autoblock list.
  const auto now = clock_.Now().to_time_t();
  const auto removed = std::erase_if(auto_blocked_, [now](const auto& e) {
    const auto expired = e.second.expiration != 0 && e.second.expiration < now;
    if (expired) {
      LOG(INFO) << "Removing Entry from autoblock list: " << e.first;
    }
    return expired;
  });
  modified = modified || removed > 0;
  if (modified) {
    save_locked();
  }
}

AutoBlocker::~AutoBlocker() = default;


void AutoBlocker::escalate_block(const std::string& ip) {
  std::lock_guard lock(mu_);
  escalate_block_locked(IpBlockKey(ip));
}

void AutoBlocker::escalate_block_locked(const std::string& ip) {
  LOG(INFO) << "escalate_block: " << ip;
  auto& item = auto_blocked_[ip];
  const auto now = clock_.Now();
  ++item.count;
  // Start counting afresh, so the connections that led to this block don't
  // count again once it ends (auto_bl_seconds can be longer than a block).
  sessions_.erase(ip);
  if (item.count <= size_int(b_.block_duration)) {
    const auto bt = parse_time_span(at(b_.block_duration, item.count - 1)).value_or(std::chrono::minutes(10));
    LOG(INFO) << "escalate_block: count: " << item.count << "; new blocked time: " << wwiv::core::to_string(bt);
    const auto exp = now + bt;
    item.expiration = exp.to_time_t();
  } else {
    LOG(INFO) << "escalate_block: permanent block; count: " << item.count;
    // We've run out of auto-blocks. Make it permanent in badip.txt, which
    // the sysop can edit to unblock it.
    bip_->Block(ip);
    if (b_.use_badip_txt) {
      auto_blocked_.erase(ip);
    } else {
      // badip.txt is turned off, so nothing would read it there: keep it
      // auto-blocked for good instead.
      item.expiration = 0;
    }
  }
  save_locked();
}

bool AutoBlocker::Connection(const std::string& address) {
  VLOG(1) << "AutoBlocker::Connection: Checking status for: " << address;
  if (!b_.auto_blocklist) {
    return true;
  }

  const auto ip = IpBlockKey(address);
  const auto now = clock_.Now();

  //
  // Synchronized from here on down
  //
  std::lock_guard<std::mutex> lock(mu_);

  if (blocked_locked(ip)) {
    // We have an auto-block and we're still blocked.
    LOG(INFO) << "Still in auto-block for ip: " << ip;
    return false;
  }
  if (b_.use_badip_txt && bip_ && bip_->IsBlocked(address)) {
    // Blocked for good, so don't start counting it again (which would
    // start a new, short auto-block). When the sysop has turned
    // badip.txt off, it's not a block, so neither is this.
    LOG(INFO) << "Already in badip.txt: " << ip;
    return false;
  }

  const auto auto_bl_sessions = b_.auto_bl_sessions;
  const auto auto_bl_seconds = b_.auto_bl_seconds;
  const auto now_t = now.to_time_t();
  const auto oldest_in_window = now_t - auto_bl_seconds;
  const auto drop_old = [oldest_in_window](std::multiset<time_t>& times) {
    times.erase(times.begin(), times.lower_bound(oldest_in_window));
  };

  // Forget addresses whose connections have all aged out, at most once
  // per window, so sessions_ doesn't keep every address ever seen.
  if (now_t - last_sweep_ >= auto_bl_seconds) {
    last_sweep_ = now_t;
    std::erase_if(sessions_, [&](auto& kv) {
      drop_old(kv.second);
      return kv.second.empty();
    });
  }

  auto& s = sessions_[ip];
  drop_old(s);
  s.emplace(now_t);
  // A connection on its own is never a burst, whatever auto_bl_sessions is.
  if (s.size() > 1 && ssize(s) >= auto_bl_sessions) {
    LOG(INFO) << "Blocking since we have " << s.size() << " sessions within " << auto_bl_seconds
              << " seconds.";
    // Don't do the hard block here, just escalate.
    escalate_block_locked(ip);
    return false;
  }
  VLOG(1) << "OK: num sessions: " << size_int(s);
  return true;
}

template <class Archive>
void serialize(Archive & ar, auto_blocked_entry_t &a) {
  SERIALIZE(a, count);
  SERIALIZE(a, expiration);
}

bool AutoBlocker::Save() {
  std::lock_guard lock(mu_);
  return save_locked();
}

bool AutoBlocker::save_locked() {
  LOG(INFO) << "AutoBlocker: Save";
  JsonFile<std::map<std::string, auto_blocked_entry_t>> file(FilePath(datadir_, "wwivd.autoblock.json"), "autoblock", auto_blocked_);
  return file.Save();
}

std::map<std::string, std::multiset<time_t>> AutoBlocker::recent_sessions() const {
  std::lock_guard lock(mu_);
  return sessions_;
}

std::map<std::string, auto_blocked_entry_t> AutoBlocker::auto_blocked() const {
  std::lock_guard lock(mu_);
  return auto_blocked_;
}

bool AutoBlocker::blocked(const std::string& ip) const {
  std::lock_guard lock(mu_);
  return blocked_locked(IpBlockKey(ip));
}

bool AutoBlocker::blocked_locked(const std::string& ip) const {
  const auto now = clock_.Now();
  if (const auto iter = auto_blocked_.find(ip); iter != std::end(auto_blocked_)) {
    if (iter->second.expiration == 0 || iter->second.expiration > now.to_time_t()) {
      // We have an auto-block and we're still blocked.
      LOG(INFO) << "Still in auto-block for ip: " << ip;
      return true;
    }
    // TODO: We're good.  Remove this entry once it ages out, what'd be an appropriate age? 1d? 1week? 1 month?
    // auto_blocked_.erase(iter);
    // Save();
  }
  return false;
}

bool AutoBlocker::Load() {
  VLOG(1) << "AutoBlocker: Load";
  JsonFile<std::map<std::string, auto_blocked_entry_t>> file(FilePath(datadir_, "wwivd.autoblock.json"), "autoblock", auto_blocked_);
  return file.Load();
}

} // namespace wwiv::wwivd
