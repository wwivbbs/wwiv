/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                Copyright (C)2017-2022, WWIV Software Services          */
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
#ifndef INCLUDED_SDK_WWIVD_CONFIG_H
#define INCLUDED_SDK_WWIVD_CONFIG_H

#include "sdk/config.h"
#include <string>
#include <vector>

namespace wwiv::sdk {

/** How the fake mailer prompt counts down the seconds left. */
enum class wwivd_mailer_countdown_t { dots, number };

/**
 * A web service that wwivd can ask for an address's country. Its reply is JSON
 * with the two-letter code in it.
 */
struct country_web_service_t {
  /** What country_lookup is set to for this one. */
  std::string id;
  /** What wwivconfig calls it. */
  std::string name;
  /** Such as "https://api.example.com". */
  std::string server;
  /** The path to ask for; the address goes at the end. */
  std::string path;
  /** JSON pointer to the country, such as "/location/country". */
  std::string country;
};

/** The web services to pick from. To support another, add it here. */
[[nodiscard]] const std::vector<country_web_service_t>& country_web_services();

struct wwivd_blocking_t {
  /** Fake mailer: callers press ESC twice within mailer_seconds to reach the BBS. */
  bool mailer_mode = false;
  /**
   * Fake mailer: check for ANSI (silently) first, so ANSI screens can be
   * shown. A caller without ANSI waits up to 3 seconds more for the prompt.
   */
  bool mailer_check_ansi = true;
  /**
   * Fake mailer: file under gfiles, without extension, shown in place of the
   * built-in prompt: NAME.ans to ANSI callers, else NAME.msg. NAME<N>.ans,
   * if present, is shown with N seconds left instead of the countdown, and
   * NAME_expired.{ans,msg} when time runs out. Empty for the built-in text.
   */
  std::string mailer_filename{"wwivd_mailer"};
  /** Fake mailer: seconds the caller has to press ESC twice (1 to 60). */
  int mailer_seconds = 10;
  wwivd_mailer_countdown_t mailer_countdown = wwivd_mailer_countdown_t::dots;
  /**
   * Fake mailer: screen column and row (from 1) for a numeric countdown for
   * ANSI callers. 0 draws it where the prompt left the cursor.
   */
  int mailer_countdown_x = 0;
  int mailer_countdown_y = 0;

  bool use_badip_txt = true;
  bool use_goodip_txt = true;
  int max_concurrent_sessions = 1;
  bool auto_blocklist = true;
  int auto_bl_sessions = 3;
  int auto_bl_seconds = 30;

  /**
   * How to find a caller's country: "off", "dns", "database", or the id of one
   * of country_web_services(). Load() fills it in if wwivd.json doesn't have it.
   */
  std::string country_lookup;
  /** For "dns": a zone that answers like zz.countries.nerd.dk did. */
  std::string dns_cc_server;
  /** For "database": an .mmdb file, relative to the BBS directory. */
  std::string country_database;
  /** Before country_lookup, this turned on "dns". Load() turns it off. */
  bool use_dns_cc = false;
  /** ISO 3166 numeric codes. */
  std::vector<int> block_cc_countries;
  std::vector<std::string> block_duration;
};

enum class wwivd_data_mode_t { socket, pipe };

struct wwivd_matrix_entry_t {
  /** Key to use when displaying this BBS in the matrix logon. */
  char key;
  /**
   * Used for semaphore names and also short-hand way to call the bbs.
   * It should be not more than 8-12 characters in length.
   */
  std::string name;
  /** Description to use to display this BBS in the matrix logon. */
  std::string description;
  /** Command to launch this BBS over Telnet */
  std::string telnet_cmd;
  /** Command to launch this BBS over SSH */
  std::string ssh_cmd;
  /** Working directory to use when launching the BBS */
  std::string working_directory;
  /** Does using this BBS require ANSI? */
  bool require_ansi{false};
  /** Start node for this bbs */
  int start_node;
  /** End node for this bbs */
  int end_node;
  /** Local node for this bbs */
  int local_node;
  /** Mode for passing data to the BBS: Socket or Named Pipe */
  wwivd_data_mode_t data_mode{wwivd_data_mode_t::socket};
  /** Is this the primary WWIV BBS */
  bool wwiv_bbs{ true };
};

class wwivd_config_t {
public:
  /** Configuration for non-bbs invocations. */

  int binkp_port{-1};
  std::string binkp_cmd;
  bool do_network_callouts{false};
  std::string network_callout_cmd;
  bool do_beginday_event{true};
  std::string beginday_cmd;

  int http_port{-1};
  /**
   * Address the HTTP status server listens on. It has no login, and shows
   * callers' addresses and handles, so it's this computer only by default.
   */
  std::string http_address{"127.0.0.1"};

  /** Blocking configuration */
  wwivd_blocking_t blocking;

  /**
   * Matrix Logon Settings
   */

  int telnet_port = 
#ifdef _WIN32
    23;
#else
    2323;
#endif
  int ssh_port{-1};
  /** Take calls (telnet, SSH and BinkP) over IPv6 too, if this computer has it. */
  bool ipv6{true};
  /**
   * How long callers get to finish when wwivd is stopped, after a warning. 0
   * hangs them up at once.
   */
  int shutdown_grace_seconds{30};
  /** Filename (under WWIV/GFILES) to display before showing the shuttle logon menu */
  std::string matrix_filename;
  /** Vector of BBS'es to display in the matrix logon. */
  std::vector<wwivd_matrix_entry_t> bbses;
  /** Should the network and bbs connections be launched minimized */
  bool launch_minimized{false};

  bool Load(const Config& config);
  bool Save(const Config& config);
};

} // namespace

#endif
