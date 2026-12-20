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
#include "bbs/bbsutl1.h"

#include "bbs/bbs.h"
#include "bbs/bbsutl.h"
#include "bbs/connect1.h"
#include "bbs/finduser.h"
#include "bbs/mmkey.h"
#include "common/com.h"
#include "common/input.h"
#include "common/output.h"
#include "common/remote_io.h"
#include "core/file.h"
#include "core/findfiles.h"
#include "core/os.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "fmt/printf.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include <chrono>
#include <filesystem>
#include <string>

// ReSharper disable once CppUnusedIncludeDirective
#include "sdk/fido/fido_util.h"
#include "sdk/net/networks.h"

using std::chrono::milliseconds;
using namespace wwiv::core;
using namespace wwiv::os;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::strings;

static const size_t MAX_CONF_LINE = 4096;


/*
 * Returns number of "words" in a specified string, using a specified set
 * of characters as delimiters.
 */
static int wordcount(const std::string& instr, const char* delimstr) {
  char szTempBuffer[MAX_CONF_LINE];
  auto i = 0;

  to_char_array(szTempBuffer, instr);
  for (auto* s = strtok(szTempBuffer, delimstr); s; s = strtok(nullptr, delimstr)) {
    i++;
  }
  return i;
}

/*
 * Returns pointer to string representing the nth "word" of a string, using
 * a specified set of characters as delimiters.
 */
static std::string extractword(int ww, const std::string& instr, const char* delimstr) {
  char buffer[MAX_CONF_LINE];
  auto i = 0;

  if (!ww) {
    return {};
  }

  to_char_array(buffer, instr);
  for (auto* s = strtok(buffer, delimstr); s && i++ < ww; s = strtok(nullptr, delimstr)) {
    if (i == ww) {
      return std::string(s);
    }
  }
  return {};
}

/**
 * Filters networks by viability.
 *
 * A viable network is:
 *   (1) has system_num reachable.
 *   (2) If the network is FTN, then tries to match zone from the network.
 *
 * Returns a vector of networks and the system names identified by the email address
 * either from system_num for WWIVnet networks, or from parsing the FidoNet Address
 * out of the email address for FTN networks.
 */
std::vector<NetworkAndName> filter_networks(std::vector<Network>& nets,
                                            const std::string& email, int system_num) {
  if (nets.empty()) {
    return {};
  }

  std::vector<NetworkAndName> viable;
  const auto ftnadr = fido::get_address_from_single_line(email);
  for (auto& net : nets) {
    set_net_num(net.network_number());
    if (const auto csne = next_system(system_num)) {
      if (net.type == network_type_t::ftn) {
        if (ftnadr.has_value() && net.try_load_nodelist()) {
          if (!net.nodelist->has_zone(ftnadr->zone())) {
            VLOG(1) << "Skipping net known to not have zone: " << net.name << "; zone: " << ftnadr->zone();
            // This nodelist is loaded and doesn't have the zone, skip it.
            continue;
          }
        }
      }
      viable.emplace_back(net, csne->name);
    }
  }
  return viable;
}

static std::optional<int> query_network(const std::vector<NetworkAndName>& nets) {
  if (nets.empty()) {
    return std::nullopt;    
  }
  if (nets.size() == 1) {
    return { nets.front().net.network_number() };
  }
  std::string onx{'Q'};
  std::set<char> odc;
  bout.nl();
  auto nn = 1;
  for (const auto& v : nets) {
    set_net_num(v.net.network_number());
    if (nn < 9) {
      onx.push_back(static_cast<char>(nn + '0'));
    } else {
      odc.insert(static_cast<char>(nn / 10));
    }
    bout.print("|#2{}|#9) {} (|#1{}|#9)\r\n", nn, v.net.name, v.system_name);
    ++nn;
  }
  bout.outstr("|#2Q|#9) Quit\r\n\n");
  bout.outstr("|#5(|#2Q|#5=|#1Quit|#5) Which network (number): ");
  if (nets.size() < 9) {
    const char ch = onek(onx);
    if (ch == 'Q' || ch == 0) {
      return std::nullopt;
    }
    const int n = ch - '1';
    return { wwiv::stl::at(nets, n).net.network_number() };
  }
  const auto mmk = mmkey(odc); 
  if (mmk == "Q") {
    return std::nullopt;
  }
  const auto selected =  to_number<int>(mmk) - 1;
  if (selected < 0 || selected >= wwiv::stl::size_int(nets)) {
    return std::nullopt;
  }
  return {wwiv::stl::at(nets, selected).net.network_number()};
}

static std::tuple<uint16_t, uint16_t> parse_internet_email_info(const std::string& email) {
  for (auto i = 0; i < wwiv::stl::size_int(a()->nets()); i++) {
    set_net_num(i);
    if (a()->current_net().type == network_type_t::internet) {
      a()->net_email_name = ToStringLowerCase(email);
      // 0 for the user, and we'll use the network.
      return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(INTERNET_EMAIL_FAKE_OUTBOUND_NODE));
    }
  }
  bout.outstr("Unknown user.\r\n");
  return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(0));
}

std::tuple<uint16_t, uint16_t> parse_ftn_email_info(const std::string& email) {
  a()->net_email_name = ToStringLowerCase(email);
  // We don't have a network name, so need to loop through them all.
  std::vector<Network> nets;
  for (const auto& net : a()->nets().networks()) {
    if (net.type == network_type_t::ftn) {
      nets.push_back(net);
    }
  }

  if (const auto o = query_network(filter_networks(nets, email, FTN_FAKE_OUTBOUND_NODE))) {
    set_net_num(o.value());
    return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(FTN_FAKE_OUTBOUND_NODE));
  }
  return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(0));
}

std::tuple<uint16_t, uint16_t> parse_local_email_info(const std::string& email) {
  if (const auto user_number = finduser1(email); user_number > 0) {
    return std::make_tuple(static_cast<uint16_t>(user_number), static_cast<uint16_t>(0));
  }
  if (iequals(email, "SYSOP")) {
    return std::make_tuple(static_cast<uint16_t>(1), static_cast<uint16_t>(0));
  }
  bout.outstr("Unknown user.\r\n");
  return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(0));
}


std::tuple<uint16_t, uint16_t> parse_wwivnet_email_info(const std::string& email, int system_number,
                                                        const std::string& network_name) {

  auto user_number = to_number<int>(email);
  if (user_number == 0 && email.front() == '#') {
    user_number = to_number<int>(email.substr(1));
  }

  a()->net_email_name = ToStringLowerCase(email);
  if (!network_name.empty()) {
    for (auto i = 0; i < wwiv::stl::size_int(a()->nets()); i++) {
      set_net_num(i);
      if (iequals(network_name, a()->network_name())) {
        if (valid_system(system_number)) {
          if (system_number == a()->current_net().sysnum) {
            return parse_local_email_info(email);
          }
          // return 0,0 since we set the net_email_name already.
          return std::make_tuple(static_cast<uint16_t>(user_number), static_cast<uint16_t>(system_number));
        }
      }
    }
    return std::make_tuple(static_cast<uint16_t>(user_number), static_cast<uint16_t>(system_number));
  }
  // We don't have a network name, so need to loop through them all.
  std::vector<Network> nets;
  for (const auto& net : a()->nets().networks()) {
    if (net.type == network_type_t::wwivnet) {
      nets.push_back(net);
    }
  }

  if (const auto o = query_network(filter_networks(nets, email, system_number))) {
    set_net_num(o.value());
    return std::make_tuple(static_cast<uint16_t>(user_number),
                           static_cast<uint16_t>(system_number));
  }
  return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(0));
}

// Returns true if s is a full zone:net/node[/point][@domain] FTN address.
// Requiring the "zone:" part keeps WWIVnet ("1@50"), Internet, and local
// addresses from being mistaken for FTN addresses.
static bool parse_full_ftn_address(const std::string& s, fido::FidoAddress& out) {
  if (s.empty() || !std::isdigit(static_cast<unsigned char>(s.front()))) {
    return false;
  }
  const auto colon = s.find(':');
  const auto slash = s.find('/');
  if (colon == std::string::npos || slash == std::string::npos || colon > slash) {
    return false;
  }
  for (const auto ch : s) {
    if (std::isspace(static_cast<unsigned char>(ch))) {
      return false;
    }
  }
  // A trailing '@' leaves an empty domain, which has_domain() reports as none.
  if (s.back() == '@') {
    return false;
  }
  const auto a = fido::try_parse_fidoaddr(s);
  if (!a || a->zone() <= 0 || a->net() < 0 || a->node() < 0 || a->point() < 0) {
    return false;
  }
  if (a->has_domain()) {
    // FTN domains are short names without periods (FSC-0045), unlike Internet
    // domains such as "example.com".
    const auto& d = a->domain();
    if (d.empty() || d.size() > 8 || d.find('.') != std::string::npos) {
      return false;
    }
  }
  out = a.value();
  return true;
}

std::optional<ftn_email_input_t> parse_ftn_email_input(const std::string& input) {
  auto s = StringTrim(input);
  if (s.empty()) {
    return std::nullopt;
  }

  ftn_email_input_t result;
  // Strip a trailing legacy "@32765" (with or without a space before it).
  if (s.ends_with(FTN_FAKE_OUTBOUND_ADDRESS)) {
    result.legacy = true;
    s = StringTrim(s.substr(0, s.size() - std::strlen(FTN_FAKE_OUTBOUND_ADDRESS)));
  }

  fido::FidoAddress addr;
  // Bare address: "1:13/0", "1:13/0.1", "1:13/0@fidonet".
  if (parse_full_ftn_address(s, addr)) {
    result.address = addr;
    return result;
  }

  // "Name (address)" or "(address)".
  if (s.ends_with(')')) {
    if (const auto open = s.rfind('('); open != std::string::npos) {
      const auto inner = StringTrim(s.substr(open + 1, s.size() - open - 2));
      if (parse_full_ftn_address(inner, addr)) {
        result.recipient_name = StringTrim(s.substr(0, open));
        result.address = addr;
        return result;
      }
    }
    return std::nullopt;
  }

  if (result.legacy) {
    // Legacy syntax always uses parentheses; leave anything else alone.
    return std::nullopt;
  }

  // "Name @ address" or "Name@address".  Use the first '@' so that a domain
  // suffix on the address ("Name @ 1:13/0@fidonet") stays with the address.
  if (const auto at = s.find('@'); at != std::string::npos && at > 0) {
    const auto name = StringTrim(s.substr(0, at));
    const auto rest = StringTrim(s.substr(at + 1));
    if (!name.empty() && name.find('(') == std::string::npos &&
        parse_full_ftn_address(rest, addr)) {
      result.recipient_name = name;
      result.address = addr;
      return result;
    }
  }
  return std::nullopt;
}

// Removes pipe color codes, control characters, and parentheses from a
// recipient name so that "name (address)" stays parseable downstream and
// nodelist data cannot inject color codes into prompts.
static std::string sanitize_ftn_recipient_name(const std::string& name) {
  std::string out;
  for (const auto ch : stripcolors(name)) {
    if (ch == '(' || ch == ')' || static_cast<unsigned char>(ch) < ' ') {
      continue;
    }
    out.push_back(ch);
  }
  out = StringTrim(out);
  // FTS-0001 limits the recipient name to 36 characters.
  if (out.size() > 36) {
    out.resize(36);
    out = StringTrim(out);
  }
  return out;
}

// Builds the "name (address)" form that email.cpp and networkf expect.
static std::string ftn_net_email_name(const std::string& name, const fido::FidoAddress& addr) {
  return StrCat(name, " (", addr.as_string(addr.has_domain(), true), ")");
}

// Handles simplified FTN NetMail addresses.  Returns nullopt if the input is
// not a simplified FTN address (or is the legacy syntax), so the caller can
// continue with the existing parsing.
static std::optional<std::tuple<uint16_t, uint16_t>> try_parse_simplified_ftn_email(
    const std::string& email_address) {
  const auto parsed = parse_ftn_email_input(email_address);
  if (!parsed) {
    return std::nullopt;
  }
  // Keep the legacy "Name (address)@32765" syntax on its existing path.
  // A legacy address without a name ("1:13/0@32765") is treated as bare.
  if (parsed->legacy && !parsed->recipient_name.empty()) {
    return std::nullopt;
  }
  constexpr auto none = std::tuple<uint16_t, uint16_t>{0, 0};
  const auto& addr = parsed->address;
  const auto addr_str = addr.as_string(addr.has_domain(), true);

  std::vector<Network> nets;
  for (const auto& net : a()->nets().networks()) {
    if (net.type == network_type_t::ftn) {
      nets.push_back(net);
    }
  }
  if (nets.empty()) {
    bout.print("\r\n|#6No FTN network is configured; cannot send to {}.\r\n", addr_str);
    return none;
  }

  // filter_networks() and query_network() change the current network, so
  // remember it and restore it if the user aborts.
  const auto orig_net = a()->net_num();
  const auto abort = [&]() {
    set_net_num(orig_net);
    return none;
  };

  // filter_networks() finds the FTN address inside parentheses.  Pass the
  // address without its domain; the domain is used below to pick a network.
  auto viable =
      filter_networks(nets, StrCat("(", addr.without_domain().as_string(false, true), ")"),
                      FTN_FAKE_OUTBOUND_NODE);
  if (viable.empty()) {
    bout.print("\r\n|#6No configured FTN network can route to {}.\r\n", addr_str);
    return abort();
  }
  if (addr.has_domain() && viable.size() > 1) {
    // Prefer networks whose own FTN address uses the requested domain, or
    // whose network name matches it when the address has no domain.
    std::vector<NetworkAndName> matching;
    for (auto& v : viable) {
      const auto own = fido::try_parse_fidoaddr(v.net.fido.fido_address);
      if (own && own->has_domain()) {
        if (iequals(own->domain(), addr.domain())) {
          matching.push_back(v);
        }
      } else if (iequals(v.net.name, addr.domain())) {
        matching.push_back(v);
      }
    }
    if (!matching.empty()) {
      viable.swap(matching);
    }
  }
  const auto selected = query_network(viable);
  if (!selected) {
    return abort();
  }
  set_net_num(selected.value());

  auto name = sanitize_ftn_recipient_name(parsed->recipient_name);
  if (name.empty()) {
    // Look up the sysop of the node in the nodelist.
    std::string sysop;
    auto& net = a()->mutable_current_net();
    if (net.try_load_nodelist()) {
      auto& nl = *net.nodelist;
      // Nodelist::contains()/entry() already fall back between addresses
      // with and without a domain.
      if (nl.contains(addr)) {
        sysop = sanitize_ftn_recipient_name(nl.entry(addr).sysop_name());
      }
    }
    bout.nl();
    if (!sysop.empty()) {
      bout.print("|#5Did you mean |#2{} ({})|#5? ", sysop, addr_str);
      if (bin.yesno()) {
        name = sysop;
      }
    }
    if (name.empty()) {
      bout.print("|#5Enter recipient name on {} (blank to abort): ", addr_str);
      name = sanitize_ftn_recipient_name(bin.input_text(36));
      if (name.empty()) {
        return abort();
      }
    }
  }

  // Existing FTN handling lowercases net_email_name; stay consistent.
  a()->net_email_name = ToStringLowerCase(ftn_net_email_name(name, addr));
  return std::tuple<uint16_t, uint16_t>{0, static_cast<uint16_t>(FTN_FAKE_OUTBOUND_NODE)};
}

std::tuple<uint16_t, uint16_t> parse_email_info(const std::string& email_address) {
  if (email_address.empty()) {
    return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(0));
  }

  if (const auto ftn = try_parse_simplified_ftn_email(email_address)) {
    return ftn.value();
  }

  if (const auto atidx = email_address.rfind('@');
    atidx != std::string::npos) {
    if (atidx == email_address.size() - 1) {
      // malformed email address of 1@
      return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(0));
    }
    const auto email = email_address.substr(0, atidx);
    if (isdigit(email_address.at(atidx + 1))) {
      // We have something like "xx @N" where N is a digit.
      const auto suffix = email_address.substr(atidx + 1);
      auto system_number = to_number<int>(suffix);
      std::string network_name;
      if (const auto dotidx = suffix.find('.'); dotidx != std::string::npos) {
        network_name = suffix.substr(dotidx + 1);
        system_number = to_number<int>(suffix.substr(0, dotidx));
      }

      if (system_number == FTN_FAKE_OUTBOUND_NODE) {
        return parse_ftn_email_info(email);
      }
      if (system_number == INTERNET_EMAIL_FAKE_OUTBOUND_NODE) {
        return parse_internet_email_info(email);
      }
      if (system_number == INTERNET_NEWS_FAKE_OUTBOUND_NODE) {
        bout.pl("|#6NNTP is not supported yet.");
        return std::make_tuple(static_cast<uint16_t>(0), static_cast<uint16_t>(0));
      }
      return parse_wwivnet_email_info(email, system_number, network_name);
    }
    return parse_internet_email_info(email);
  }
  // No @, so just a local address.
  return parse_local_email_info(email_address);
}

std::string username_system_net_as_string(uint16_t un, const std::string& user_name, uint16_t sn,
                                          const std::string& network_name) {
  std::ostringstream ss;
  if (un) {
    ss << "#" << un;
  } else {
    ss << user_name;
  }
  if (sn > 0) {
    ss << " @" << sn;
  }
  if (!network_name.empty()) {
    ss << "." << network_name;
  }
  return ss.str();
}

std::string username_system_net_as_string(uint16_t un, const std::string& user_name, uint16_t sn) {
  return username_system_net_as_string(un, user_name, sn, "");
}

/**
 * Queries user and verifies system password.
 * @return true if the password entered is valid.
 */
bool ValidateSysopPassword() {
  bout.nl();
  if (!so()) {
    return false;
  }
  if (!a()->sess().incom()) {
    return true;
  }
  const auto password = bin.input_password("|#7SY: ", 20);
  return password == a()->config()->system_password();
}

/**
 * Hangs up the modem if user online. Whether using modem or not.
 */
void hang_it_up() {
  VLOG(1) << "hang_it_up()";
  if (!a()->sess().ok_modem_stuff()) {
    return;
  }
  if (!bout.remoteIO()->disconnect()) {
    LOG(WARNING) << "remoteIO->disconnect() returned false.";
  }
  a()->Hangup();
}

/**
 * Plays a sound definition file (*.sdf) through PC speaker. SDF files
 * should reside in the gfiles dir. The only params passed to function are
 * filename and false if playback is not abortable, true if it is abortable. If no
 * extension then .SDF is appended. A full path to file may be specified to
 * override gfiles dir. Format of file is:
 *
 * <freq> <duration in ms> [pause_delay in ms]
 * 1000 1000 50
 *
 * Returns true if successful, else returns false. The pause_delay is optional and
 * is used to insert silences between tones.
 */
bool play_sdf(const std::string& sound_filename, bool abortable) {
  if (sound_filename.empty()) {
    return false;
  }

  std::filesystem::path full_pathname;
  // append gfiles directory if no path specified
  if (sound_filename.find(File::pathSeparatorChar) == std::string::npos) {
    full_pathname = FilePath(a()->config()->gfilesdir(), sound_filename);
  } else {
    full_pathname = sound_filename;
  }

  // append .SDF if no extension specified
  if (!full_pathname.has_extension()) {
    full_pathname.replace_extension(".sdf");
  }

  // Must Exist
  if (!File::Exists(full_pathname)) {
    return false;
  }

  // must be able to open read-only
  TextFile soundFile(full_pathname, "rt");
  if (!soundFile.IsOpen()) {
    return false;
  }

  // scan each line, ignore lines with words<2
  std::string soundLine;
  while (soundFile.ReadLine(&soundLine)) {
    if (abortable && bin.bkbhit()) {
      break;
    }
    const auto nw = wordcount(soundLine, DELIMS_WHITE);
    if (nw >= 2) {
      const auto freq = to_number<int>(extractword(1, soundLine, DELIMS_WHITE));
      auto dur = to_number<int>(extractword(2, soundLine, DELIMS_WHITE));

      // only play if freq and duration > 0
      if (freq > 0 && dur > 0) {
        auto pause_delay = 0;
        if (nw > 2) {
          pause_delay = to_number<int>(extractword(3, soundLine, DELIMS_WHITE));
        }
        sound(freq, milliseconds(dur));
        if (pause_delay > 0) {
          sleep_for(milliseconds(pause_delay));
        }
      }
    }
  }

  return true;
}

/**
 * Describes the area code as listed in regions.dat
 * @param nAreaCode The area code to describe
 */
std::string describe_area_code(int nAreaCode) {
  const auto candidate = FilePath(a()->config()->datadir(), REGIONS_DAT);
  const auto path = FindFile(candidate).value_or(candidate);
  TextFile file(path, "rt");
  if (!file.IsOpen()) {
    // Failed to open regions area code file
    return "";
  }

  std::string previous;
  std::string current;
  while (file.ReadLine(&current)) {
    const auto current_town = to_number<int>(current);
    if (current_town == nAreaCode) {
      return previous;
    }
    if (current_town == 0) {
      // Only set this on values that are town names and not area codes.
      previous = current;
    }
  }
  return "";
}

/**
 * Describes the Town (area code + prefix) as listed in the regions file.
 * @param nAreaCode The area code to describe
 * @param nTargetTown The phone number prefix to describe
 * @return the description for the specified area code.
 */
std::string describe_area_code_prefix(int nAreaCode, int nTargetTown) {
  const auto regions_dir = FilePath(a()->config()->datadir(), REGIONS_DIR);
  const auto filename = fmt::sprintf("%s.%-3d", REGIONS_DIR, nAreaCode);
  const auto candidate = FilePath(regions_dir, filename);
  const auto path = FindFile(candidate).value_or(candidate);
  TextFile file(path, "rt");
  if (!file.IsOpen()) {
    // Failed to open regions area code file
    return "";
  }

  std::string previous;
  std::string current;
  while (file.ReadLine(&current)) {
    const auto current_town = to_number<int>(current);
    if (current_town == nTargetTown) {
      return previous;
    }
    if (current_town == 0) {
      // Only set this on values that are town names and not area codes.
      previous = current;
    }
  }
  return "";
}
