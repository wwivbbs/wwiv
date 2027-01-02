/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5                            */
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
#include "sdk/wwivd_config.h"

#include "core/cereal_utils.h"
#include "core/file.h"
#include "core/jsonfile.h"
#include "sdk/config.h"

#include <cereal/access.hpp>
#include <cereal/cereal.hpp>

using namespace wwiv::core;

#ifdef DELETE
#undef DELETE
#endif  // DELETE

CEREAL_SPECIALIZE_FOR_ALL_ARCHIVES(wwiv::sdk::wwivd_data_mode_t,
                                   cereal::specialization::non_member_load_save_minimal);
CEREAL_SPECIALIZE_FOR_ALL_ARCHIVES(wwiv::sdk::wwivd_mailer_countdown_t,
                                   cereal::specialization::non_member_load_save_minimal);

namespace cereal {

template <class Archive> std::string save_minimal(Archive const&, const wwiv::sdk::wwivd_data_mode_t& t) {
  return to_enum_string<wwiv::sdk::wwivd_data_mode_t>(
      t, {"socket", "pipe"});
}

template <class Archive>
void load_minimal(Archive const&, wwiv::sdk::wwivd_data_mode_t& t, const std::string& v) {
  t = from_enum_string<wwiv::sdk::wwivd_data_mode_t>(
      v, {"socket", "pipe"});
}

template <class Archive>
std::string save_minimal(Archive const&, const wwiv::sdk::wwivd_mailer_countdown_t& t) {
  return to_enum_string<wwiv::sdk::wwivd_mailer_countdown_t>(t, {"dots", "number"});
}

template <class Archive>
void load_minimal(Archive const&, wwiv::sdk::wwivd_mailer_countdown_t& t, const std::string& v) {
  t = from_enum_string<wwiv::sdk::wwivd_mailer_countdown_t>(v, {"dots", "number"});
}

} // namespace cereal

namespace wwiv::sdk {

template <class Archive>
void serialize(Archive& ar, wwivd_blocking_t &b) {
  SERIALIZE(b, mailer_mode);
  SERIALIZE(b, mailer_check_ansi);
  SERIALIZE(b, mailer_filename);
  SERIALIZE(b, mailer_seconds);
  SERIALIZE(b, mailer_countdown);
  SERIALIZE(b, mailer_countdown_x);
  SERIALIZE(b, mailer_countdown_y);
  SERIALIZE(b,use_badip_txt);
  SERIALIZE(b, use_goodip_txt);
  SERIALIZE(b, max_concurrent_sessions);

  SERIALIZE(b, auto_blocklist);
  SERIALIZE(b, auto_bl_sessions);
  SERIALIZE(b, auto_bl_seconds);
  SERIALIZE(b, country_lookup);
  SERIALIZE(b, country_database);
  SERIALIZE(b, use_dns_cc);
  SERIALIZE(b, dns_cc_server);
  SERIALIZE(b, block_cc_countries);
  SERIALIZE(b, block_duration);
}

template <class Archive>
void serialize(Archive& ar, wwivd_matrix_entry_t &a) {
  SERIALIZE(a, description);
  SERIALIZE(a, end_node);
  SERIALIZE(a, key);
  SERIALIZE(a, local_node);
  SERIALIZE(a, name);
  SERIALIZE(a, require_ansi);
  SERIALIZE(a, ssh_cmd);
  SERIALIZE(a, start_node);
  SERIALIZE(a, telnet_cmd);
  SERIALIZE(a, data_mode);
  SERIALIZE(a, working_directory);
  SERIALIZE(a, wwiv_bbs);
}

template <class Archive>
void serialize(Archive & ar, wwivd_config_t &a) {
  SERIALIZE(a, telnet_port);
  SERIALIZE(a, ssh_port);
  SERIALIZE(a, ipv6);
  SERIALIZE(a, shutdown_grace_seconds);
  SERIALIZE(a, binkp_port);
  SERIALIZE(a, binkp_cmd);
  SERIALIZE(a, do_network_callouts);
  SERIALIZE(a, network_callout_cmd);
  SERIALIZE(a, do_beginday_event);
  SERIALIZE(a, beginday_cmd);
  SERIALIZE(a, http_address);
  SERIALIZE(a, http_port);
  SERIALIZE(a, matrix_filename);
  SERIALIZE(a, bbses);
  SERIALIZE(a, launch_minimized);
  SERIALIZE(a, blocking);
}

const std::vector<country_web_service_t>& country_web_services() {
  static const std::vector<country_web_service_t> services{
      {"country.is", "country.is", "https://api.country.is", "/", "/country"},
      {"internetdata", "InternetData", "https://api.internetdata.io", "/", "/location/country"},
      {"ip2location", "IP2Location.io", "https://api.ip2location.io", "/?ip=", "/country_code"},
      {"ipwhois", "ipwhois.io", "https://ipwho.is", "/", "/country_code"},
  };
  return services;
}

// Moves the settings from before country_lookup to it.
static void upgrade_country_lookup(wwivd_blocking_t& b) {
  if (b.dns_cc_server.ends_with("nerd.dk")) {
    // It was the default, and it's gone.
    b.dns_cc_server.clear();
  }
  if (b.country_lookup.empty()) {
    b.country_lookup = b.use_dns_cc && !b.dns_cc_server.empty() ? "dns" : "off";
  }
  b.use_dns_cc = false;
}

bool wwivd_config_t::Load(const Config & config) {
  JsonFile<wwivd_config_t> file(FilePath(config.datadir(), "wwivd.json"), "wwivd", *this);
  const auto loaded = file.Load();
  upgrade_country_lookup(blocking);
  return loaded;
}

bool wwivd_config_t::Save(const Config & config) {
  JsonFile<wwivd_config_t> file(FilePath(config.datadir(), "wwivd.json"), "wwivd", *this);
  return file.Save();
}

}
