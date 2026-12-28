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

#ifndef INCLUDED_SDK_NET_SUB_SUBSCRIBE_H
#define INCLUDED_SDK_NET_SUB_SUBSCRIBE_H

#include "sdk/config.h"
#include "sdk/net/net.h"
#include "sdk/net/subs_lst.h"
#include "sdk/subxtr.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace wwiv::sdk::net {

class NetPacket;

struct subscribe_settings_t {
  std::string read_acs{"user.sl >= 10"};
  std::string post_acs{"user.sl >= 20"};
  uint16_t maxmsgs{5000};
  std::string conf;
  bool send_requests{true};
  bool email_manual{false};
  bool apply_ansi{false};
};

enum class subscribe_status_t { available, carried, local, unknown_host, invalid };

struct subscribe_selection_t {
  subs_lst_entry_t entry;
  // Empty means use the default.
  std::string name;
  std::string filename;
};

struct subscribe_plan_t {
  std::vector<subboard_t> subs;
  // Indexes into the selection list for each planned sub.
  std::vector<size_t> selections;
  std::vector<std::string> skipped;
  std::string error;
};

struct subscribe_result_t {
  bool saved{false};
  std::vector<subboard_t> added;
  int requests{0};
  int emails{0};
  std::vector<std::string> manual;
  std::vector<std::string> failed_requests;
  std::vector<std::string> warnings;
  std::string error;
};

using subscribe_hosts_t = std::map<uint16_t, std::string>;

/** The defaults //BE uses for a new message sub. */
subboard_t default_message_sub();

/** Known nodes and their names, from bbsdata.net. */
subscribe_hosts_t load_subscribe_hosts(const Network& net);

/** Loads subs, refusing to fall back to legacy files if subs.json exists but can't be read. */
bool load_subs_for_subscribe(const Config& config, Subs& subs);

/** Returns the index of the local sub carrying stype on this network, or -1. */
int find_subscribed_sub(const Subs& subs, int net_num, const std::string& stype);

subscribe_status_t get_subscribe_status(const Subs& subs, const Network& net, int net_num,
                                        const subscribe_hosts_t& hosts,
                                        const subs_lst_entry_t& entry);

bool valid_sub_filename(const std::string& filename);

/** Returns a unique lowercase filename, avoiding other subs and existing message files. */
std::string unique_sub_filename(const Config& config, const Subs& subs, const std::string& base,
                                const std::vector<std::string>& reserved = {});

/** Returns true if the filename is used by a sub or has message files on disk. */
bool sub_filename_in_use(const Config& config, const Subs& subs, const std::string& filename);

subboard_t make_network_sub(const subs_lst_entry_t& entry, int net_num,
                            const subscribe_settings_t& settings);

subscribe_plan_t plan_subscriptions(const Config& config, const Subs& subs, const Network& net,
                                    int net_num, const subscribe_hosts_t& hosts,
                                    const std::vector<subscribe_selection_t>& selections,
                                    const subscribe_settings_t& settings);

/** Enables new-scan and clears the last-read pointer for newly appended subs. */
bool update_qscan_for_added_subs(const Config& config, int first_sub, int count);

NetPacket make_sub_request_packet(uint16_t main_type, int host, const std::string& stype,
                                  const Network& net);

/** Reloads subs, appends the selected subs, saves, and then queues requests. */
subscribe_result_t add_subscriptions(const Config& config, const std::vector<Network>& networks,
                                     int net_num,
                                     const std::vector<subscribe_selection_t>& selections,
                                     const subscribe_settings_t& settings,
                                     const subscribe_plan_t* reviewed = nullptr);

} // namespace wwiv::sdk::net

#endif
