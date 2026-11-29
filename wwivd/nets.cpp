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

#include "wwivd/nets.h"

#include "core/datetime.h"
#include "core/log.h"
#include "core/os.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/status.h"
#include "sdk/fido/fido_callout.h"
#include "sdk/fido/fido_util.h"
#include "sdk/net/callout.h"
#include "sdk/net/callouts.h"
#include "sdk/net/contact.h"
#include "sdk/net/networks.h"
#include "wwivd/connection_data.h"
#include "wwivd/sessions.h"
#include "wwivd/signals.h"
#include "wwivd/wwivd.h"
#include "wwivd/wwivd_non_http.h"

#include <map>
#include <memory>
#include <string>
#include <stop_token>
#include <vector>

namespace wwiv::wwivd {

using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;
using namespace wwiv::strings;
using namespace wwiv::os;

// TODO(rushfan): Add tests for new stuff in here.

bool BeginDayRetry::should_run(const std::string& today, const std::string& last_date,
                               std::chrono::system_clock::time_point now) const {
  if (today == last_date) {
    return false;
  }
  if (attempted_date_ != today) {
    return true;
  }
  return now - attempted_at_ >= retry_interval_;
}

void BeginDayRetry::attempted(const std::string& today,
                              std::chrono::system_clock::time_point now) {
  attempted_date_ = today;
  attempted_at_ = now;
}

static NetworkContact network_contact_from_last_time(const fido::FidoAddress& address,
                                                     const DateTime& t, int ftn_bytes_waiting) {
  network_contact_record ncr{};
  ncr.address = address.as_string();
  ncr.ncr.bytes_waiting = ftn_bytes_waiting;
  ncr.ncr.lastcontact = t.to_daten_t();
  ncr.ncr.lasttry = t.to_daten_t();
  return NetworkContact{ncr};
}

static void one_net_ftn_callout(const Config& config, const Network& net, const wwivd_config_t& c,
                                std::shared_ptr<NodeManager> nodes, int network_number,
                                Sessions& sessions) {
  const fido::FidoCallout callout(config.root_directory(), config.max_backups(), net);

  // TODO(rushfan): 1. Right now we just keep the map of last call-out
  // time in memory, but we should checkpoint this to disk and reload
  // on startup.
  // 2. Also we should look for files outbound to the node so that we can
  // handle min_k right.
  // 3. We should look for outbound files to other addresses we don't
  // know about and then figure out how to contact them (since their
  // address is in the nodelist_.
  // Keyed by UUID, not number: the network list is re-read on every pass,
  // and a network's number changes if networks.json is reordered. The UUID
  // also survives a rename. Networks loaded from networks.dat may have none.
  static std::map<std::string, std::map<fido::FidoAddress, time_t>> last_contact;
  auto& current_last_contact =
      last_contact[net.uuid.empty() ? StrCat("name:", net.name) : net.uuid.to_string()];

  for (const auto& [address, node_config] : callout.node_configs_map()) {
    if (sessions.stopping()) {
      return;
    }
    const auto& callout_config = node_config.callout_config;
    if (!allowed_to_call(callout_config)) {
      // Is the call out bit set.
      continue;
    }
    auto ncn = network_contact_from_last_time(address,
                                              DateTime::from_time_t(current_last_contact[address]),
                                              ftn_bytes_waiting(net, address));
    if (!should_call(ncn, callout_config, DateTime::now())) {
      // Has it been long enough, or do we have enough k waiting.
      continue;
    }
    // 1: Update the last contact time to now.
    current_last_contact[address] = DateTime::now().to_time_t();
    // 2: Call it.
    LOG(INFO) << "ftn: should call out to: " << address.as_string() << "." << net.name;
    const std::map<char, std::string> params = {{'N', address.as_string()},
                                           {'T', std::to_string(network_number)}};
    const auto cmd = CreateCommandLine(c.network_callout_cmd, params);
    if (!ExecCommandAndWait(c, *nodes, cmd, StrCat("[", get_pid(), "]"), -1, SocketHandle{}, {},
                            &sessions)) {
      LOG(ERROR) << "Error executing command: '" << cmd << "'";
    }
  }
}

static void one_net_wwivnet_callout(const Network& net, const wwivd_config_t& c,
                                    std::shared_ptr<NodeManager> nodes, int network_number,
                                    Sessions& sessions) {
  VLOG(2) << "one_net_wwivnet_callout: @" << net.sysnum << "; name: " << net.name;
  Contact contact(net);
  const Callout callout(net, 0);
  for (const auto& kv : callout.callout_config()) {
    if (sessions.stopping()) {
      return;
    }
    VLOG(2) << "one_net_wwivnet_callout: node @" << kv.first;
    auto* const ncn = contact.contact_rec_for(kv.first);
    if (ncn == nullptr) {
      VLOG(2) << "ncn == nullptr for node @" << kv.first;
      continue;
    }
    if (!allowed_to_call(kv.second, DateTime::now())) {
      VLOG(2) << "!allowed_to_call: #" << kv.second.sysnum;
      continue;
    }
    if (!should_call(*ncn, kv.second, DateTime::now())) {
      VLOG(2) << "!should_call: #" << kv.second.sysnum;
      continue;
    }
    // Call it.
    LOG(INFO) << "should call out to: " << kv.first << "." << net.name;
    const std::map<char, std::string> params = {{'N', std::to_string(kv.first)},
                                           {'T', std::to_string(network_number)}};
    const auto cmd = CreateCommandLine(c.network_callout_cmd, params);
    if (!ExecCommandAndWait(c, *nodes, cmd, StrCat("[", get_pid(), "]"), -1, SocketHandle{}, {},
                            &sessions)) {
      LOG(ERROR) << "Error executing command: " << cmd;
    }
  }
}

static void one_callout_loop(const Config& config, const wwivd_config_t& c,
                             std::shared_ptr<NodeManager> nodes, Sessions& sessions) {
  VLOG(1) << "do_wwivd_callouts: one_callout_loop: ";
  const Networks networks(config);
  const auto& nets = networks.networks();
  for (const auto& net : nets) {
    // @T is the network's place among all networks (what --net expects),
    // including the internet and news ones that aren't called out on.
    if (net.type == network_type_t::wwivnet) {
      one_net_wwivnet_callout(net, c, nodes, net.network_number(), sessions);
    } else if (net.type == network_type_t::ftn) {
      one_net_ftn_callout(config, net, c, nodes, net.network_number(), sessions);
    }
  }
}

// Runs on the callout thread until wwivd shuts down.
static void do_wwivd_callout_loop(const std::stop_token& st, const Config& config,
                                  const wwivd_config_t& original_config,
                                  std::shared_ptr<NodeManager> nodes, Sessions& sessions) {
  auto c{original_config};

  StatusMgr sm(config.datadir(), [](int) {});
  BeginDayRetry beginday;
  auto last_callout = DateTime::now().to_system_clock();
  while (!st.stop_requested()) {
    if (take_reload_request()) {
      // Only the callout and beginday settings are reloaded. Everything
      // else (ports, BBSes, blocking) needs wwivd to be restarted.
      LOG(INFO) << "Received HUP: Reloading the network callout and beginday settings. "
                   "Restart wwivd to apply other changes.";
      c.Load(config);
    }
    if (c.do_network_callouts) {
      if (auto now = DateTime::now().to_system_clock(); now - last_callout > 60s) {
        last_callout = DateTime::now().to_system_clock();
        one_callout_loop(config, c, nodes, sessions);
      }
    }
    if (!sleep_unless_stopped(st, 5s)) {
      return;
    }

    if (c.do_beginday_event) {
      const auto ld = sm.get_status()->last_date();
      const auto d = date();
      VLOG(4) << "Doing beginday check";
      if (const auto now = std::chrono::system_clock::now(); beginday.should_run(d, ld, now)) {
        LOG(INFO) << "Executing beginday event. (" << d << " != " << ld << ")";
        beginday.attempted(d, now);
        const std::map<char, std::string> params{};
        const auto cmd = CreateCommandLine(c.beginday_cmd, params);
        if (!ExecCommandAndWait(c, *nodes, cmd, StrCat("[", get_pid(), "]"), -1, SocketHandle{}, {},
                                &sessions)) {
          LOG(ERROR) << "Error executing [BeginDay Event]: '" << cmd << "'";
        }
        if (sm.get_status()->last_date() != d) {
          LOG(WARNING) << "[BeginDay Event] didn't update the date in status.dat to " << d
                       << "; trying again in an hour.";
        }
      }
    }
  }
}

void do_wwivd_callouts(const Config& config, const wwivd_config_t& c,
                       std::shared_ptr<NodeManager> nodes, Sessions& sessions) {
  if (c.do_network_callouts) {
    LOG(INFO) << "WWIVD is handling network callouts.";
  }
  if (c.do_beginday_event) {
    LOG(INFO) << "WWIVD is handling beginday event.";
  }
  // config outlives sessions (see Main), and c is copied.
  sessions.start([&config, c, nodes, &sessions](const std::stop_token& st) {
    do_wwivd_callout_loop(st, config, c, nodes, sessions);
  });
}

} // namespace wwiv
