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
#include "wwivd/node_manager.h"

#include "sdk/config.h"
#include "sdk/instance.h"
#include "sdk/wwivd_config.h"

#include "core/file.h"
#include "core/log.h"
#include "core/net.h"
#include "core/stl.h"
#include "fmt/format.h"
#include "wwivd/ips.h"
#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include <unordered_map>

using wwiv::core::File;
using wwiv::stl::contains;

namespace wwiv::wwivd {

std::string to_string(ConnectionType t) {
  switch (t) {
  case ConnectionType::BINKP:
    return "BinkP";
  case ConnectionType::HTTP:
    return "HTTP";
  case ConnectionType::SSH:
    return "SSH";
  case ConnectionType::TELNET:
    return "Telnet";
  case ConnectionType::UNKNOWN:
    return "*UNKNOWN*";
  }
  return "*UNKNOWN*";
}

NodeManager::NodeManager(const wwiv::sdk::Config& config, const std::string& name,
                         ConnectionType type, int start, int end, bool wwiv_bbs)
    : config_(config), name_(name), type_(type), start_(start), end_(end), wwiv_bbs_(wwiv_bbs) {
  for (auto i = start; i <= end; i++) {
    clear_node(i);
  }
}

NodeManager::NodeManager(const wwiv::sdk::Config& config, const wwiv::sdk::wwivd_matrix_entry_t& bbs)
  : NodeManager(config, bbs.name, ConnectionType::TELNET, bbs.start_node, bbs.end_node, bbs.wwiv_bbs) {}

NodeManager::NodeManager(const wwiv::sdk::Config& config, ConnectionType type)
  : NodeManager(config, to_string(type), type, 0, 0, false) {}

NodeManager::~NodeManager() = default;

// static 
std::string NodeManager::status_string(const NodeStatus& n) {
  auto s = n.description;
  if (n.connected) {
    s += " [";
    s += to_string(n.type);
    s += "]";
  }
  return s;
}

std::vector<std::string> NodeManager::status_lines() {
  std::lock_guard<std::mutex> lock(mu_);
  free_finished_leftovers_locked();
  std::vector<std::string> v;
  for (const auto& n : nodes_) {
    const auto node = n.first > 0 ? fmt::format("Node #{} ", n.first) : std::string{};
    v.push_back(fmt::format("{} {}{}", name_, node, status_string(n.second)));
  }

  return v;
}

bool NodeManager::update_nodes() {
  if (!wwiv_bbs_) {
    return false;
  }

  wwiv::sdk::Instances instances(config_);
  if (!instances) {
    LOG(WARNING) << "Unable to read Instance information.";
    return false;
  }

  std::lock_guard<std::mutex> lock(mu_);
  for (const auto& inst : instances) {
    if (inst.node_number() < start_ || inst.node_number() > this->end_) {
      continue;
    }
    auto& n = status_for_unlocked(inst.node_number());
    if (inst.updated().to_system_clock() < (std::chrono::system_clock::now() - std::chrono::hours(6))) {
      LOG(WARNING) << "Stale instance: " << inst.updated().to_string();
    }
    n.connected = inst.online();
    n.instance_online = inst.online();
    n.user_number = inst.user_number();
    if (n.connected) {
      n.description = inst.location_description();
      n.connection_time = inst.started().to_system_clock();
    }
  }
  return true;
}

std::vector<NodeStatus> NodeManager::nodes() {
  std::lock_guard<std::mutex> lock(mu_);
  free_finished_leftovers_locked();
  std::vector<NodeStatus> v;
  for (const auto& n : nodes_) {
    // Only include nodes within the valid range [start_, end_]
    if (n.first >= start_ && n.first <= end_) {
      v.emplace_back(n.second);
    }
  }

  return v;
}

NodeStatus& NodeManager::status_for_unlocked(int node) { return nodes_[node]; }

NodeStatus NodeManager::status_for_copy(int node) {
  std::lock_guard<std::mutex> lock(mu_);
  auto n = status_for_unlocked(node);
  return n;
}

void NodeManager::set_node(int node, ConnectionType type, const std::string& description) {
  std::lock_guard<std::mutex> lock(mu_);
  auto& n = status_for_unlocked(node);
  n.node = node;
  n.type = type;
  n.description = description;
  n.connected = true;
}

void NodeManager::set_pid(int node, int pid) {
  std::lock_guard<std::mutex> lock(mu_);
  auto& n = status_for_unlocked(node);
  n.pid = pid;
}

void NodeManager::clear_node(int node) {
  std::lock_guard<std::mutex> lock(mu_);
  auto& n = status_for_unlocked(node);
  n.node = node;
  n.type = type_;
  n.connected = false;
  n.acquired = false;
  n.instance_online = false;
  n.leftover.reset();
  n.description = "Waiting for Call";
}

void NodeManager::AdoptLeftoverNode(int node, const node_process_t& process,
                                    const std::filesystem::path& sem_file) {
  std::lock_guard<std::mutex> lock(mu_);
  auto& n = status_for_unlocked(node);
  n.node = node;
  n.type = type_;
  n.acquired = true;
  n.connected = true;
  n.pid = process.pid;
  n.leftover = process;
  n.leftover_file = sem_file;
  n.description = fmt::format("In use by pid {} (started before wwivd)", process.pid);
}

void NodeManager::free_finished_leftovers_locked() {
  for (auto& [num, n] : nodes_) {
    if (!n.leftover || NodeProcessRunning(*n.leftover)) {
      continue;
    }
    LOG(INFO) << name_ << " node #" << num << ": pid " << n.leftover->pid
              << " (started before wwivd) has exited; the node is free.";
    if (File::Exists(n.leftover_file) && !File::Remove(n.leftover_file, true)) {
      LOG(WARNING) << "Unable to remove " << n.leftover_file;
    }
    n.leftover.reset();
    n.acquired = false;
    n.instance_online = false;
    n.connected = false;
    n.pid = 0;
    n.type = type_;
    n.description = "Waiting For Call";
  }
}

int NodeManager::nodes_used() {
  std::lock_guard<std::mutex> lock(mu_);
  free_finished_leftovers_locked();
  return static_cast<int>(
      std::ranges::count_if(nodes_, [](const auto& e) { return e.second.acquired; }));
}

std::optional<int> NodeManager::AcquireNode(const std::string& peer) {
  std::lock_guard<std::mutex> lock(mu_);
  free_finished_leftovers_locked();
  for (auto& e : nodes_) {
    if (!e.second.acquired && !e.second.instance_online) {
      e.second.acquired = true;
      e.second.connected = true;
      e.second.type = type_;
      e.second.peer = peer;
      auto const now = std::chrono::system_clock::now();
      e.second.connection_time = now;
      e.second.description = "Connecting...";
      return e.second.node;
    }
  }
  return std::nullopt;
}

bool NodeManager::ReleaseNode(int node) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!nodes_.contains(node)) {
    return false;
  }
  auto& n = nodes_.at(node);
  if (!n.acquired) {
    return false;
  }
  n.acquired = false;
  n.instance_online = false;
  n.connected = false;
  n.type = type_;
  n.description = "Waiting For Call";
  return true;
}

/**
 * What address counts as for the connection limit. A whole LAN usually shares
 * one private /64, so its computers count separately, as they do with IPv4.
 */
static std::string ConnectionLimitKey(const std::string& address) {
  return wwiv::core::is_private_address(address) ? address : IpBlockKey(address);
}

ConcurrentConnections::ConcurrentConnections(int max_num) : max_num_(max_num) {}
ConcurrentConnections::~ConcurrentConnections() = default;

bool ConcurrentConnections::acquire(const std::string& address) {
  const auto peer = ConnectionLimitKey(address);
  VLOG(1) << "ConcurrentConnections::acquire: " << peer;
  std::lock_guard<std::mutex> lock(connection_mu_);
  const auto cur = map_[peer];
  VLOG(2) << "ConcurrentConnections: cur: " << cur << "; max_num_: " << max_num_;
  if (cur < max_num_) {
    map_[peer] = cur + 1;
    VLOG(2) << "ConcurrentConnections: (post increment) cur: " << cur << "; max_num_: " << max_num_;
    return true;
  }
  return false;
}

bool ConcurrentConnections::release(const std::string& address) {
  const auto peer = ConnectionLimitKey(address);
  std::lock_guard<std::mutex> lock(connection_mu_);
  const auto cur = map_[peer] - 1;
  if (cur > 0) {
    map_[peer] = cur;
  } else {
    map_.erase(peer);
  }
  return true;
}


} // namespace wwiv
