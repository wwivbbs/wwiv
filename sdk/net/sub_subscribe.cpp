/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)1998-2022, WWIV Software Services             */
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

#include "sdk/net/sub_subscribe.h"

#include "core/datetime.h"
#include "core/file.h"
#include "core/log.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "sdk/bbslist.h"
#include "sdk/conf/conf.h"
#include "sdk/conf/conf_set.h"
#include "sdk/filenames.h"
#include "sdk/net/legacy_net.h"
#include "sdk/net/packets.h"
#include "sdk/qscan.h"
#include "sdk/vardec.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <set>
#include <system_error>
#include <utility>

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::sdk::net {

namespace {

bool is_alnum(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool reserved_filename(const std::string& filename) {
  const auto f = ToStringLowerCase(filename);
  static const std::set<std::string> reserved{"email", "noname", "con",  "prn",  "aux",  "nul",
                                              "com1",  "com2",   "com3", "com4", "com5", "com6",
                                              "com7",  "com8",   "com9", "lpt1", "lpt2", "lpt3",
                                              "lpt4",  "lpt5",   "lpt6", "lpt7", "lpt8", "lpt9"};
  return reserved.contains(f);
}

bool valid_subtype(const std::string& stype) {
  if (stype.empty() || stype.size() > 7) {
    return false;
  }
  return std::all_of(stype.begin(), stype.end(),
                     [](char c) { return is_alnum(c) || c == '_' || c == '-'; });
}

void collect_message_files(const std::filesystem::path& dir, const std::string& ext,
                           std::set<std::string>& used) {
  std::error_code ec;
  std::filesystem::directory_iterator it(dir, ec);
  const std::filesystem::directory_iterator end;
  for (; !ec && it != end; it.increment(ec)) {
    const auto p = it->path();
    if (iequals(p.extension().string(), ext)) {
      used.insert(ToStringLowerCase(p.stem().string()));
    }
  }
}

std::set<std::string> used_filenames(const Config& config, const Subs& subs) {
  std::set<std::string> used;
  for (const auto& s : subs.subs()) {
    used.insert(ToStringLowerCase(s.filename));
  }
  collect_message_files(config.datadir(), ".sub", used);
  collect_message_files(config.msgsdir(), ".dat", used);
  return used;
}

std::string sanitize_filename(const std::string& base) {
  std::string f;
  for (const auto c : ToStringLowerCase(base)) {
    if (is_alnum(c) || c == '_' || c == '-') {
      f.push_back(c);
    }
    if (f.size() == 8) {
      break;
    }
  }
  return f.empty() ? "sub" : f;
}

std::string choose_filename(const std::set<std::string>& used, const std::string& base) {
  const auto f = sanitize_filename(base);
  if (!used.contains(f) && !reserved_filename(f)) {
    return f;
  }
  for (int i = 2;; ++i) {
    const auto suffix = std::to_string(i);
    const auto candidate = f.substr(0, 8 - suffix.size()) + suffix;
    if (!used.contains(candidate) && !reserved_filename(candidate)) {
      return candidate;
    }
  }
}

std::string limited(std::string s, size_t n) {
  StringTrim(&s);
  if (s.size() > n) {
    s.resize(n);
    StringTrim(&s);
  }
  return s;
}

} // namespace

subboard_t default_message_sub() {
  subboard_t r{};
  r.name = "** New WWIV Message Sub **";
  r.filename = "NONAME";
  r.key = 0;
  r.read_acs = "user.sl >= 10";
  r.post_acs = "user.sl >= 20";
  r.anony = 0;
  r.maxmsgs = 5000;
  r.storage_type = 2;
  return r;
}

subscribe_hosts_t load_subscribe_hosts(const Network& net) {
  subscribe_hosts_t hosts;
  const auto list = BbsListNet::ReadBbsDataNet(net.dir);
  for (const auto& [node, rec] : list.node_config()) {
    const auto len = std::find(rec.name, rec.name + sizeof(rec.name), '\0') - rec.name;
    hosts[node] = std::string(rec.name, static_cast<size_t>(len));
  }
  return hosts;
}

bool load_subs_for_subscribe(const Config& config, Subs& subs) {
  if (File::Exists(FilePath(config.datadir(), SUBS_JSON))) {
    std::vector<subboard_t> fresh;
    try {
      if (!Subs::LoadFromJSON(config.datadir(), SUBS_JSON, fresh)) {
        return false;
      }
    } catch (const std::exception& e) {
      LOG(ERROR) << "Unable to read subs.json: " << e.what();
      return false;
    }
    subs.set_subs(std::move(fresh));
    return true;
  }
  return subs.Load();
}

int find_subscribed_sub(const Subs& subs, int net_num, const std::string& stype) {
  for (int i = 0; i < subs.size(); ++i) {
    for (const auto& n : subs.sub(static_cast<size_t>(i)).nets) {
      if (n.net_num == net_num && iequals(n.stype, stype)) {
        return i;
      }
    }
  }
  return -1;
}

subscribe_status_t get_subscribe_status(const Subs& subs, const Network& net, int net_num,
                                        const subscribe_hosts_t& hosts,
                                        const subs_lst_entry_t& entry) {
  if (find_subscribed_sub(subs, net_num, entry.stype) >= 0) {
    return subscribe_status_t::carried;
  }
  if (!valid_subtype(entry.stype)) {
    return subscribe_status_t::invalid;
  }
  if (entry.host > 0 && entry.host == net.sysnum) {
    return subscribe_status_t::local;
  }
  if (entry.host <= 0 || !hosts.contains(static_cast<uint16_t>(entry.host))) {
    return subscribe_status_t::unknown_host;
  }
  return subscribe_status_t::available;
}

std::vector<stale_sub_t> find_stale_subs(const Subs& subs, const Network& net, int net_num,
                                         const subs_lst_t& list, const subscribe_hosts_t& hosts) {
  std::vector<stale_sub_t> result;
  for (int i = 0; i < subs.size(); ++i) {
    const auto& sub = subs.sub(static_cast<size_t>(i));
    for (const auto& n : sub.nets) {
      if (n.net_num != net_num) {
        continue;
      }
      // Host 0 means this board hosts the sub. A host equal to this board's node
      // is treated the same way.
      if (n.host <= 0 || n.host == net.sysnum) {
        continue;
      }

      stale_sub_t stale;
      stale.sub_index = i;
      stale.name = sub.name;
      stale.filename = sub.filename;
      stale.stype = n.stype;
      stale.host = n.host;

      // Without a usable subs.lst, only the host node can be checked.
      if (list.found && !list.entries.empty()) {
        const subs_lst_entry_t* listed = nullptr;
        for (const auto& e : list.entries) {
          if (iequals(e.stype, n.stype)) {
            listed = &e;
            break;
          }
        }
        if (listed == nullptr) {
          stale.reasons.push_back(stale_sub_reason_t::not_listed);
        } else {
          stale.listed = true;
          stale.listed_host = listed->host;
          if (listed->host != n.host) {
            stale.reasons.push_back(stale_sub_reason_t::host_mismatch);
          }
        }
      }
      if (!hosts.empty() && !hosts.contains(static_cast<uint16_t>(n.host))) {
        stale.reasons.push_back(stale_sub_reason_t::host_missing);
      }
      if (!stale.reasons.empty()) {
        result.push_back(std::move(stale));
      }
    }
  }
  return result;
}

std::string stale_sub_reason_text(const stale_sub_t& stale, stale_sub_reason_t reason) {
  switch (reason) {
  case stale_sub_reason_t::not_listed:
    return "subtype is no longer listed in subs.lst";
  case stale_sub_reason_t::host_mismatch:
    return fmt::format("subs.lst lists host @{} instead of @{}", stale.listed_host, stale.host);
  case stale_sub_reason_t::host_missing:
    return fmt::format("host @{} is not in bbsdata.net", stale.host);
  }
  return {};
}

bool valid_sub_filename(const std::string& filename) {
  if (filename.empty() || filename.size() > 8 || reserved_filename(filename)) {
    return false;
  }
  return std::all_of(filename.begin(), filename.end(),
                     [](char c) { return is_alnum(c) || c == '_' || c == '-'; });
}

std::string toggle_subscribe_conference(const std::string& selected, char key) {
  conf_set_t set;
  set.from_string(selected);
  set.toggle(to_upper_case_char(key));
  return set.to_string();
}

std::string unknown_subscribe_conferences(const std::string& selected,
                                          const std::set<conference_t>& confs) {
  std::string unknown;
  for (const auto c : ToStringUpperCase(selected)) {
    if (std::none_of(confs.begin(), confs.end(), [c](const conference_t& conf) {
          return to_upper_case_char(conf.key.key()) == c;
        })) {
      unknown.push_back(c);
    }
  }
  return unknown;
}

std::string unique_sub_filename(const Config& config, const Subs& subs, const std::string& base,
                                const std::vector<std::string>& reserved) {
  auto used = used_filenames(config, subs);
  for (const auto& r : reserved) {
    used.insert(ToStringLowerCase(r));
  }
  return choose_filename(used, base);
}

bool sub_filename_in_use(const Config& config, const Subs& subs, const std::string& filename) {
  return used_filenames(config, subs).contains(ToStringLowerCase(filename));
}

subboard_t make_network_sub(const subs_lst_entry_t& entry, int net_num,
                            const subscribe_settings_t& settings) {
  auto r = default_message_sub();
  r.desc = limited(entry.description, 60);
  r.name = limited(entry.description, 40);
  const auto stype = ToStringUpperCase(entry.stype);
  if (r.name.empty()) {
    r.name = stype;
  }
  r.filename = sanitize_filename(stype);
  r.read_acs = settings.read_acs;
  r.post_acs = settings.post_acs;
  r.maxmsgs = settings.maxmsgs;
  r.conf.from_string(settings.conf);
  if (entry.options & OPTION_NO_TAG) {
    r.anony |= anony_no_tag;
  }
  if (entry.options & OPTION_NETVAL) {
    r.anony |= anony_val_net;
  }
  if (settings.apply_ansi && (entry.options & OPTION_ANSI)) {
    r.anony |= anony_ansi_only;
  }
  subboard_network_data_t n{};
  n.stype = stype;
  n.net_num = static_cast<int16_t>(net_num);
  n.host = entry.host;
  n.category = entry.category;
  r.nets.push_back(std::move(n));
  return r;
}

subscribe_plan_t plan_subscriptions(const Config& config, const Subs& subs, const Network& net,
                                    int net_num, const subscribe_hosts_t& hosts,
                                    const std::vector<subscribe_selection_t>& selections,
                                    const subscribe_settings_t& settings) {
  subscribe_plan_t plan;
  auto used = used_filenames(config, subs);
  std::set<std::string> planned;

  // Reserve explicitly chosen filenames first so automatic names don't take them.
  for (const auto& sel : selections) {
    if (!sel.filename.empty() && get_subscribe_status(subs, net, net_num, hosts, sel.entry) ==
                                     subscribe_status_t::available) {
      const auto f = ToStringLowerCase(sel.filename);
      if (!valid_sub_filename(f)) {
        plan.error = fmt::format("Invalid filename '{}' for {}.", sel.filename, sel.entry.stype);
        return plan;
      }
      if (!used.insert(f).second) {
        plan.error = fmt::format("Filename '{}' for {} is already in use.", f, sel.entry.stype);
        return plan;
      }
    }
  }

  for (size_t i = 0; i < selections.size(); ++i) {
    const auto& sel = selections[i];
    const auto& e = sel.entry;
    const auto status = get_subscribe_status(subs, net, net_num, hosts, e);
    if (status != subscribe_status_t::available ||
        !planned.insert(ToStringUpperCase(e.stype)).second) {
      plan.skipped.push_back(e.stype);
      continue;
    }
    auto r = make_network_sub(e, net_num, settings);
    if (!sel.name.empty()) {
      const auto name = limited(sel.name, 40);
      if (!name.empty()) {
        r.name = name;
      }
    }
    if (!sel.filename.empty()) {
      r.filename = ToStringLowerCase(sel.filename);
    } else {
      r.filename = choose_filename(used, e.stype);
      used.insert(r.filename);
    }
    plan.subs.push_back(std::move(r));
    plan.selections.push_back(i);
  }

  if (subs.subs().size() + plan.subs.size() > config.max_subs()) {
    plan.error = fmt::format("Adding {} subs would exceed the maximum of {} subs. "
                             "Select fewer subs or increase the maximum.",
                             plan.subs.size(), config.max_subs());
  }
  return plan;
}

bool update_qscan_for_added_subs(const Config& config, int first_sub, int count) {
  const auto path = FilePath(config.datadir(), USER_QSC);
  if (count <= 0 || !File::Exists(path)) {
    return true;
  }
  const auto len = config.qscn_len();
  const size_t max_subs = config.max_subs();
  const size_t max_dirs = config.max_dirs();
  if (len <= 0 || first_sub < 0 ||
      static_cast<size_t>(len) < calculate_qscan_length(max_subs, max_dirs) ||
      static_cast<size_t>(first_sub) + static_cast<size_t>(count) > max_subs) {
    LOG(ERROR) << "Unable to update user.qsc: unexpected record size or sub number.";
    return false;
  }
  // Use WWIV's File, as the BBS does, so opening it takes the same lock.
  File file(path);
  if (!file.Open(File::modeReadWrite | File::modeBinary, File::shareDenyReadWrite)) {
    return false;
  }
  const auto end = file.length();
  const auto records = static_cast<int64_t>(end) / len;
  std::vector<uint32_t> record((static_cast<size_t>(len) + 3) / 4);
  // [0] current sub, then directory new-scan bits, sub new-scan bits, and
  // last-read pointers.
  const size_t scan = 1 + (max_dirs + 31) / 32;
  const size_t pointers = scan + (max_subs + 31) / 32;
  // Record 0 isn't a user.
  for (int64_t user = 1; user < records; ++user) {
    const auto pos = static_cast<File::size_type>(user * len);
    if (file.Seek(pos, File::Whence::begin) != pos || file.Read(record.data(), len) != len) {
      return false;
    }
    for (int i = first_sub; i < first_sub + count; ++i) {
      const auto n = static_cast<size_t>(i);
      record[scan + n / 32] |= (uint32_t{1} << (n % 32));
      record[pointers + n] = 0;
    }
    if (file.Seek(pos, File::Whence::begin) != pos || file.Write(record.data(), len) != len) {
      return false;
    }
  }
  file.Close();
  return true;
}

NetPacket make_sub_request_packet(uint16_t main_type, int host, const std::string& stype,
                                  const Network& net) {
  net_header_rec nh{};
  nh.tosys = static_cast<uint16_t>(host);
  nh.touser = 1;
  nh.fromsys = net.sysnum;
  nh.fromuser = 1;
  nh.main_type = main_type;
  // always use 0 since we use the "stype" field
  nh.minor_type = 0;
  nh.list_len = 0;
  nh.daten = daten_t_now();
  nh.method = 0;
  // This is an alphanumeric sub type.
  auto text = ToStringUpperCase(stype);
  text.push_back('\0');
  nh.length = static_cast<uint32_t>(text.size());
  return NetPacket(nh, {}, std::move(text));
}

subscribe_result_t add_subscriptions(const Config& config, const std::vector<Network>& networks,
                                     int net_num,
                                     const std::vector<subscribe_selection_t>& selections,
                                     const subscribe_settings_t& settings,
                                     const subscribe_plan_t* reviewed) {
  subscribe_result_t result;
  if (net_num < 0 || static_cast<size_t>(net_num) >= networks.size()) {
    result.error = "Invalid network number.";
    return result;
  }
  auto net = networks[static_cast<size_t>(net_num)];
  if (net.type != network_type_t::wwivnet || net.sysnum == 0) {
    result.error = "This network isn't a configured WWIVnet network.";
    return result;
  }
  net.dir = File::absolute(config.root_directory(), net.dir);

  Subs subs(config.datadir(), networks, config.max_backups());
  if (!load_subs_for_subscribe(config, subs)) {
    result.error = "Unable to read the existing subs. Nothing was changed.";
    return result;
  }
  const auto hosts = load_subscribe_hosts(net);
  const auto plan = plan_subscriptions(config, subs, net, net_num, hosts, selections, settings);
  if (!plan.error.empty()) {
    result.error = plan.error;
    return result;
  }
  if (plan.subs.empty()) {
    result.error = "There are no available subs to add.";
    return result;
  }
  if (reviewed) {
    bool same = reviewed->subs.size() == plan.subs.size();
    for (size_t i = 0; same && i < plan.subs.size(); ++i) {
      same = reviewed->subs[i].filename == plan.subs[i].filename &&
             reviewed->subs[i].name == plan.subs[i].name &&
             reviewed->subs[i].nets.front().stype == plan.subs[i].nets.front().stype;
    }
    if (!same) {
      result.error = "The subs changed while you were reviewing them. Nothing was changed; "
                     "please review them again.";
      return result;
    }
  }

  const auto first = subs.size();
  for (const auto& s : plan.subs) {
    subs.add(s);
  }
  if (!subs.Save()) {
    result.error = "Unable to save the new subs. No requests were sent.";
    return result;
  }
  result.saved = true;
  result.added = plan.subs;
  if (!update_qscan_for_added_subs(config, first, static_cast<int>(plan.subs.size()))) {
    result.warnings.push_back("Unable to update user.qsc for the new subs.");
  }
  if (!settings.send_requests) {
    return result;
  }

  std::string pending;
  for (size_t i = 0; i < plan.subs.size(); ++i) {
    const auto& n = plan.subs[i].nets.front();
    const auto& e = selections[plan.selections[i]].entry;
    if (e.options & OPTION_AUTO) {
      if (pending.empty()) {
        pending = create_pend(net.dir, false, 'r');
      }
      const auto packet = make_sub_request_packet(main_type_sub_add_req, n.host, n.stype, net);
      if (!pending.empty() && write_wwivnet_packet(FilePath(net.dir, pending), packet)) {
        ++result.requests;
      } else {
        result.failed_requests.push_back(n.stype);
      }
    } else if (settings.email_manual) {
      net_header_rec nh{};
      nh.tosys = static_cast<uint16_t>(n.host);
      nh.touser = 1;
      nh.fromsys = net.sysnum;
      nh.fromuser = 1;
      nh.main_type = main_type_email;
      nh.daten = daten_t_now();
      const auto title = StrCat("Sub type ", n.stype, " - ADD request");
      const auto text = StrCat("Please add @", net.sysnum, " to sub type ", n.stype, ".\r\n");
      const auto fn = create_pend(net.dir, false, 'r');
      if (!fn.empty() && send_network_email(fn, net, nh, {}, text, config.sysop_name(), title)) {
        ++result.emails;
      } else {
        result.failed_requests.push_back(n.stype);
      }
    } else {
      result.manual.push_back(fmt::format("{} (@{})", n.stype, n.host));
    }
  }
  return result;
}

} // namespace wwiv::sdk::net
