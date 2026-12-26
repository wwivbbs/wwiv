/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*            Copyright (C)2016-2022, WWIV Software Services              */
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
#include "sdk/fido/fido_util.h"

#include "core/datetime.h"
#include "core/file.h"
#include "core/findfiles.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "fmt/printf.h"
#include "sdk/fido/fido_address.h"
#include "sdk/fido/fido_directories.h"
#include "sdk/fido/fido_packets.h"
#include "sdk/fido/flo_file.h"
#include "sdk/msgapi/hyphen_wrap.h"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;
using namespace wwiv::strings;

namespace wwiv::sdk::fido {

constexpr char CZ = 26;

// We use DDHHMMSS like SBBSECHO v2 does.
std::string packet_name(const DateTime& dt) {
  const auto buf = dt.to_string("%d%H%M%S");
  return StrCat(buf, ".pkt");
}

std::string bundle_name(const wwiv::sdk::fido::FidoAddress& source,
                        const wwiv::sdk::fido::FidoAddress& dest, const std::string& extension) {
  // Use unsigned 16-bit values so that a negative difference is not
  // sign-extended to eight hex digits when passed to sprintf.
  const auto net = static_cast<uint16_t>(source.net() - dest.net());
  const auto node = static_cast<uint16_t>(source.node() - dest.node());

  return fmt::sprintf("%04.4x%04.4x.%s", net, node, extension);
}

std::string net_node_name(const FidoAddress& dest, const std::string& extension) {
  // Net and node numbers above 32767 are negative int16_t values, so format
  // them as unsigned 16-bit values to keep each one at four hex digits.
  return fmt::sprintf("%04.4x%04.4x.%s", static_cast<uint16_t>(dest.net()),
                      static_cast<uint16_t>(dest.node()), extension);
}

std::string flo_name(const FidoAddress& dest, fido_bundle_status_t status) {
  std::string extension = "flo";
  if (status != fido_bundle_status_t::unknown) {
    extension[0] = static_cast<char>(status);
  }
  return net_node_name(dest, extension);
}

std::string bundle_name(const FidoAddress& source, const FidoAddress& dest, int dow,
                        int bundle_number) {
  return bundle_name(source, dest, dow_extension(dow, bundle_number));
}

std::vector<std::string> dow_prefixes() {
  return std::vector<std::string> {"su", "mo", "tu", "we", "th", "fr", "sa", "su"};
}

std::string dow_extension(int dow_num, int bundle_number) {
  // TODO(rushfan): Should we assert of bundle_number > 25 (0-9=10, + a-z=26 = 0-35)

  const auto dow = dow_prefixes();
  auto ext = at(dow, dow_num);
  auto c = static_cast<char>('0' + bundle_number);
  if (bundle_number > 9) {
    c = static_cast<char>('a' + bundle_number - 10);
  }
  ext.push_back(c);
  return ext;
}

bool is_bundle_file(const std::string& name) {
  const auto dot = name.find_last_of('.');
  if (dot == std::string::npos) {
    return false;
  }
  auto ext = name.substr(dot + 1);
  if (ext.length() != 3) {
    return false;
  }
  ext.pop_back();
  const auto dow = dow_prefixes();
  return contains(dow, ToStringLowerCase(ext));
}

bool is_packet_file(const std::string& name) {
  const auto dot = name.find_last_of('.');
  if (dot == std::string::npos) {
    return false;
  }
  auto ext = name.substr(dot + 1);
  if (ext.length() != 3) {
    return false;
  }
  StringLowerCase(&ext);
  return ext == "pkt";
}

static std::string control_file_extension(fido_bundle_status_t status) {
  std::string s = "flo";
  s[0] = static_cast<char>(status);
  return s;
}

std::string control_file_name(const wwiv::sdk::fido::FidoAddress& dest,
                              fido_bundle_status_t status) {
  const auto net = static_cast<uint16_t>(dest.net());
  const auto node = static_cast<uint16_t>(dest.node());

  const auto ext = control_file_extension(status);
  return fmt::sprintf("%04.4x%04.4x.%s", net, node, ext);
}

// 10 Nov 16  21:15:45
std::string daten_to_fido(time_t t) {
  const auto dt = DateTime::from_time_t(t);
  return dt.to_string("%d %b %y  %H:%M:%S");
}

// Format: 10 Nov 16  21:15:45
daten_t fido_to_daten(std::string d) {
  try {
    std::vector<std::string> months = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                             "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::stringstream stream(d);
    // localtime() returns a buffer every thread shares.
    auto t = DateTime::now().to_tm();
    stream >> t.tm_mday;
    std::string mon_str;
    stream >> mon_str;
    if (!contains(months, mon_str)) {
      // Unparsable date. return now.
      return daten_t_now();
    }
    t.tm_mon = static_cast<int>(
        std::distance(months.begin(), std::find(months.begin(), months.end(), mon_str)));
    int year;
    stream >> year;
    year %= 100;
    // This will work until 2099.
    t.tm_year = 100 + year;

    std::string hms;
    stream >> hms;
    auto parts = SplitString(hms, ":");
    // TODO(rushfan): Investigate the "- 1" on the hour. FTS-0001 hours are
    // 00-23 and tm_hour is 0-23 too, so this looks like an off-by-one that
    // makes every FTN date an hour early. daten_to_fido() doesn't subtract
    // an hour, so a round trip loses one. It came in with the first version
    // (0e480efa8, 2016-11-17). Guesses as to why:
    // - Copied from the tm_mon handling, where "- 1" is right since months
    //   are 1-based. (Here tm_mon comes from an index, so it isn't needed.)
    // - A DST workaround. The first version started from tm t{}, so
    //   tm_isdst was 0, and mktime() treated every time as standard time.
    //   During daylight time that's an hour off, and "- 1" may have been
    //   tuned against a packet's date rather than fixing tm_isdst. Today t
    //   starts from now, so tm_isdst is the current DST state, not the
    //   message date's; setting tm_isdst = -1 would be the real fix.
    // - Making up for a timezone difference with the sending system (FTN
    //   dates are the sender's local time, with no zone) seen in testing.
    // The test only checks the result is > 0, so nothing pins the hour.
    t.tm_hour = to_number<int>(at(parts, 0)) - 1;
    t.tm_min = to_number<int>(at(parts, 1));
    t.tm_sec = to_number<int>(at(parts, 2));

    auto result = mktime(&t);
    if (result < 0) {
      // Error.. return now so we don't blow stuff up.
      result = time_t_now();
    }
    return DateTime::from_time_t(result).to_daten_t();  
  } catch (const std::exception& e) {
    LOG(ERROR) << "exception in fido_to_daten('" << d << "'): " << e.what();
    return daten_t_now();
  }
}

std::string to_net_node(const wwiv::sdk::fido::FidoAddress& a) {
  return StrCat(a.net(), "/", a.node());
}

std::string to_zone_net_node(const wwiv::sdk::fido::FidoAddress& a) {
  return StrCat(a.zone(), ":", to_net_node(a));
}

std::string to_zone_net_node_point(const wwiv::sdk::fido::FidoAddress& a) {
  return StrCat(to_zone_net_node(a), ".", a.point());
}

std::vector<std::string> split_message(const std::string& s) {
  std::string temp(s);
  temp.erase(std::remove(temp.begin(), temp.end(), 10), temp.end());
  temp.erase(std::remove(temp.begin(), temp.end(), '\x8d'), temp.end());
  return SplitString(temp, "\r");
}

/**
 * \brief Type of control line. Control-A Kludge or non-control-a like AREA, or none.
 */
enum class FtnControlLineType { control_a, plain_control_line, none };

static FtnControlLineType determine_kludge_line_type(const std::string& line) {
  if (line.empty()) {
    return FtnControlLineType::none;
  }
  if (line.front() == 0x01) {
    return line.size() > 1 ? FtnControlLineType::control_a : FtnControlLineType::none;
  }
  if (line.starts_with("AREA:") || line.starts_with("SEEN-BY: ")) {
    return FtnControlLineType::plain_control_line;
  }
  return FtnControlLineType::none;
}

std::string FidoToWWIVText(const std::string& ft, bool convert_control_codes) {
  // Some editors just use \n for line endings, we need \r\n for
  // FidoToWWIVText to work.  Replace the sole \n with \r\n
  const auto lf_only = ft.find('\r') == std::string::npos;

  // Split text into lines and process one at a time
  // this is easier to handle control lines, etc.
  std::string wt;
  for (const auto& sc : ft) {
    if (const auto c = static_cast<unsigned char>(sc); c == 0x8d) {
      // FIDOnet style Soft CR. Convert to CR
      wt.push_back(13);
    } else if (c == 10) {
      // NOP. We're skipping LF's so we can split on CR unless we only
      // have LF.
      if (lf_only) {
        wt.push_back(13);
      }
    } else {
      wt.push_back(c);
    }
  }

  auto lines = SplitString(wt, "\r", false);
  wt.clear();

  if (!convert_control_codes) {
    for (const auto& line : lines) {
      wt.append(line).append("\r\n");
    }
    return wt;
  }

  for (auto line : lines) {
    if (line.empty()) {
      wt.append("\r\n");
      continue;
    }

    // According to FSC-0068. Kludge lines are not normally displayed
    // when reading messages.
    switch (determine_kludge_line_type(line)) {
    case FtnControlLineType::control_a: {
      line = line.substr(1);
      wt.push_back(4);
      wt.push_back('0');
    } break;
    case FtnControlLineType::plain_control_line: {
      wt.push_back(4);
      wt.push_back('0');
    } break;
    case FtnControlLineType::none:
    default:
      break;
    }
    wt.append(line).append("\r\n");
  }
  return wt;
}

/**
 * Returns true if line is a ^A kludge that belongs in the FTN header.
 * The trailer kludges ^APATH: and ^AVIA: return false so they stay after
 * the body.
 */
static bool is_header_kludge(std::string_view line) {
  if (line.empty() || line.front() != '\001') {
    return false;
  }
  // ^APATH: and ^AVIA: belong in the trailer after the origin line.
  const auto kludge = line.substr(1);
  return !istarts_with(kludge, "PATH:") && !istarts_with(kludge, "VIA:");
}

/**
 * Moves the FTN header control lines to the top of converted text.
 *
 * WWIV stores ^D0 kludges wherever they were written, and a locally posted
 * message has its ^D0PID: (and ^D0MSGID:/^D0REPLY: on a reply) after the
 * sender, date, RE:, and BY: lines. FTN requires the AREA: line first (for
 * echomail), then all ^A kludge lines, then the message body. Keep any
 * leading AREA: lines first, then the ^A lines in their original order, then
 * everything else in its original order. SEEN-BY: lines are not moved, so
 * they stay after the body. The trailer kludges ^APATH: and ^AVIA: are not
 * header kludges either, so they also stay after the body.
 */
static std::string move_ftn_header_lines_to_top(const std::string& ft) {
  const auto ends_with_cr = !ft.empty() && ft.back() == '\r';
  auto lines = SplitString(ft, "\r", false);
  if (ends_with_cr && !lines.empty() && lines.back().empty()) {
    // SplitString reports the text after the final CR as an empty line.
    lines.pop_back();
  }

  std::vector<std::string> area_lines;
  std::vector<std::string> kludge_lines;
  std::vector<std::string> body_lines;
  auto in_leading_area = true;
  for (const auto& line : lines) {
    if (in_leading_area && line.starts_with("AREA:")) {
      area_lines.push_back(line);
      continue;
    }
    // An AREA: line is only an FTN header when it leads the text, so any
    // other line, including a kludge, ends the leading AREA: lines.
    in_leading_area = false;
    if (is_header_kludge(line)) {
      kludge_lines.push_back(line);
    } else {
      body_lines.push_back(line);
    }
  }
  if (kludge_lines.empty() && area_lines.empty()) {
    return ft;
  }

  std::string result;
  for (const auto* group : {&area_lines, &kludge_lines, &body_lines}) {
    for (const auto& line : *group) {
      result.append(line).push_back('\r');
    }
  }
  if (!ends_with_cr && !result.empty()) {
    // The original text did not end with a CR (a trailing soft wrap).
    result.pop_back();
  }
  return result;
}

/**
 * Returns true if an outbound FTN line is a quoted line: optional leading
 * pipe color codes, then 0-4 initials (letters, digits, or bytes >= 0x80,
 * the same initials #1890 accepts before '>'), then one or more '>'
 * characters.  Control and trailer lines (kludges starting with ^A, AREA:,
 * SEEN-BY:, the tearline "---", and the " * Origin:" line) are never quotes.
 */
static bool is_ftn_quote_line(const std::string& line) {
  if (line.empty() || line.front() == '\001' || line.starts_with("AREA:") ||
      line.starts_with("SEEN-BY:") || line.starts_with("---") || line.starts_with(" * Origin:")) {
    return false;
  }
  auto pipe_color_length = [&line](std::string::size_type pos) -> std::string::size_type {
    if (line[pos] != '|' || pos + 2 >= line.size()) {
      return 0;
    }
    const auto c1 = static_cast<unsigned char>(line[pos + 1]);
    const auto c2 = static_cast<unsigned char>(line[pos + 2]);
    if (std::isdigit(c1) && std::isdigit(c2)) {
      return 3;
    }
    if (line[pos + 1] == '#' && std::isdigit(c2)) {
      return 3;
    }
    return 0;
  };

  auto initials = 0;
  auto saw_marker = false;
  for (std::string::size_type i = 0; i < line.size();) {
    if (const auto color_length = pipe_color_length(i); color_length > 0) {
      i += color_length;
      continue;
    }
    if (line[i] == '>') {
      saw_marker = true;
      ++i;
      // Additional '>' characters mark deeper nesting.
      while (i < line.size() && line[i] == '>') {
        ++i;
      }
      // A '>' run followed by '=' is a comparison (>=, >>=), not a quote.
      if (i < line.size() && line[i] == '=') {
        return false;
      }
      break;
    }
    const auto c = static_cast<unsigned char>(line[i]);
    if (!(std::isalpha(c) || std::isdigit(c) || c >= 0x80) || ++initials > 4) {
      return false;
    }
    ++i;
  }
  return saw_marker;
}

std::string WWIVToFidoText(const std::string& wt, const wwiv_to_fido_options& opts) {
  auto temp = wt;
  // Fido Text is CR, not CRLF, so remove the LFs
  temp.erase(std::remove(temp.begin(), temp.end(), 10), temp.end());
  // Also remove the soft CRs since WWIV has no concept.
  // TODO(rushfan): Is this really needed.
  temp.erase(std::remove(temp.begin(), temp.end(), '\x8d'), temp.end());
  // Remove the trailing control-Z or trailing null characters (if one exists).
  while (!temp.empty() && (temp.back() == CZ || temp.back() == 0)) {
    temp.pop_back();
  }

  // Split this into lines, then we'll handle converting of
  // WWIV style control codes to FTN style kludges as needed.
  const auto lines = SplitString(temp, "\r", false);
  std::ostringstream out;
  // True when the previous line written ended with a hyphen-wrap mark, so
  // no CR was written and this line continues it.  Such a continuation is
  // not the start of a line and must not be indented as a quote.
  auto previous_hyphen_wrapped = false;
  for (auto line : lines) {
    if (line.empty()) {
      // Handle the empty line case first. Everything else can assume non-empty now.
      out << "\r";
      previous_hyphen_wrapped = false;
      continue;
    }
    // WWIV control lines start with ^D.  ^D0 kludges are written or dropped
    // above, but included ^D1-^D9 lines continue below with the ^D and digit
    // stripped, so remember them here and never indent them as quotes.
    const auto is_control = line.front() == 0x04;
    if (line.front() == 0x04 && line.size() > 2) {
      // WWIV style control code.
      const auto code = at(line, 1);
      if (code < '0' || code > '9') {
        // Bogus control-D line, let's skip.
        VLOG(1) << "Invalid control-D line: '" << line << "'";
        continue;
      }
      // Strip WWIV control off.
      line = line.substr(2);
      const int8_t code_num = code - '0';
      if (code == '0') {
        if (line.starts_with("MSGID:") || line.starts_with("REPLY:") ||
            line.starts_with("PID:")) {
          // Handle ^A Control Lines
          out << "\001" << line << "\r";
        } else if (line.starts_with("AREA:") || line.starts_with("SEEN-BY: ")) {
          // Handle kludge lines that do not start with ^A
          out << line << "\r";
        }
        // Skip all ^D0 lines other than ones we know.  A written kludge ends
        // with a CR.  A dropped one writes nothing, so the next line written
        // still continues a hyphen wrap, and the flag is left as it was.
        if (line.starts_with("MSGID:") || line.starts_with("REPLY:") || line.starts_with("PID:") ||
            line.starts_with("AREA:") || line.starts_with("SEEN-BY: ")) {
          previous_hyphen_wrapped = false;
        }
        continue;
      }
      if (code_num > opts.max_optional_val_to_include) {
        // Skip values higher than we want.
        continue;
      }
    } else if (line.front() == 0x04) {
      // skip ^D line that's not well formed (i.e. more than 2 characters lone)
      // TODO(rushfan): Open question should we emit a blank line for a ^DN line that
      //                is exactly 2 chars long?
      continue;
    }
    auto hyphen_wrapped = false;
    if (line.back() == 0x01 /* CA */) {
      // A line ending in ^A means it soft-wrapped.
      line.pop_back();
      // FSED marks a soft wrap after an in-word hyphen ("well-" / "known")
      // with ^C^F just before the ^A. Drop the mark and join the next line
      // directly instead of writing a CR inside the word.
      hyphen_wrapped = msgapi::strip_hyphen_wrap_marker(line);
    }
    // Popping the ^A (and a hyphen-wrap mark) can leave the line empty.
    if (!line.empty() && line.front() == 0x02 /* CB */) {
      // Starting with CB is centered. Let's just strip it.
      line = line.substr(1);
    }

    // Strip out WWIV color codes.  Build the converted line separately so
    // quote indentation can look at it after color conversion or stripping.
    std::string converted;
    const auto line_size = size_int(line);
    for (auto i = 0; i < line_size; i++) {
      const auto c = line[i];
      if (c == 0x03) {
        if (++i >= line_size) {
          // We're at the end.
          continue;
        }
        if (opts.wwiv_heart_color_codes && opts.allow_any_pipe_codes) {
          const auto color = at(opts.colors,line[i] - '0');
          converted += fmt::format("|{:02}", color);
        }
        continue;
      }
      if (c == '|' && opts.allow_any_pipe_codes && opts.wwiv_pipe_color_codes && (line_size - i) > 2 && line[i+1] == '#') {
        const auto color = at(opts.colors, line[i + 2] - '0');
        converted += fmt::format("|{:02}", color);
        if (i < line_size) {
          ++i;
        }
        if (i < line_size) {
          ++i;
        }
        continue;
      }
      if (c == '|' && !opts.allow_any_pipe_codes) {
        ++i;
        if (i < line_size) {
          ++i;
        }
        continue;
      }
      converted += c;
    }
    // Optionally indent quoted lines with one or two leading spaces.  Lines
    // that already start with a space are left alone, and values outside
    // 0-2 are clamped to that range.
    const auto indent_spaces = std::clamp(opts.indent_quotes, 0, 2);
    if (indent_spaces > 0 && !previous_hyphen_wrapped && !is_control && !converted.empty() &&
        converted.front() != ' ' && is_ftn_quote_line(converted)) {
      converted.insert(0, static_cast<std::string::size_type>(indent_spaces), ' ');
    }
    out << converted;
    if (!hyphen_wrapped) {
      out << "\r";
    }
    previous_hyphen_wrapped = hyphen_wrapped;
  }
  return move_ftn_header_lines_to_top(out.str());
}

std::optional<FidoAddress> get_address_from_single_line(const std::string& line) {
  const auto start = line.find_last_of('(');
  const auto end = line.find_last_of(')');
  if (start == std::string::npos || end == std::string::npos) {
    return std::nullopt;
  }

  const auto astr = line.substr(start + 1, end - start - 1);
  try {
    return FidoAddress(astr);
  } catch (std::exception&) {
    return std::nullopt;
  }
}

std::optional<FidoAddress> get_address_from_origin(const std::string& text) {
  auto lines = split_message(text);
  for (const auto& line : lines) {
    if (line.starts_with(" * Origin:")) {
      return get_address_from_single_line(line);
    }
  }
  return std::nullopt;
}

FidoAddress get_address_from_packet(const FidoPackedMessage& msg, const packet_header_2p_t& header) {
  if (auto a = get_address_from_origin(msg.vh.text)) {
    return a.value();
  }
  auto zone = header.orig_zone;
  if (zone <= 0) {
    zone = header.qm_orig_zone;
  }
  const auto net = msg.nh.orig_net;
  const auto node = msg.nh.orig_node;
  const auto point = header.orig_point;
  return FidoAddress(zone, net, node, point, "");
}

FidoAddress get_address_from_stored_message(const FidoStoredMessage& msg) {
  if (auto a = get_address_from_origin(msg.text)) {
    return a.value();
  }
  const auto zone = msg.nh.orig_zone;
  const auto net = msg.nh.orig_net;
  const auto node = msg.nh.orig_node;
  const auto point = msg.nh.orig_point;
  return FidoAddress(zone, net, node, point, "");
}

// Returns a vector of valid routes.
// A valid route is Zone:*, Zone:Net/*
static std::vector<std::string> parse_routes(const std::string& routes) {
  std::vector<std::string> result;
  auto raw = SplitString(routes, " ");
  for (const auto& rr : raw) {
    result.push_back(StringTrim(rr));
  }
  return result;
}

enum class RouteMatch { yes, no, exclude };

// route can be a mask of: {Zone:*, Zone:Net/*, or Zone:Net/node}
// also a route can be negated with ! in front of it.
static RouteMatch matches_route(const wwiv::sdk::fido::FidoAddress& a, const std::string& route) {
  auto r = StringTrim(route);

  auto positive = RouteMatch::yes;

  // Negated route.
  if (r.starts_with("!")) {
    r = r.substr(1);
    positive = RouteMatch::exclude;
  }

  // Just a "*: for the route.
  if (r == "*") {
    return positive;
  }

  // No wild card, so see if it's a complete route.
  if (!r.ends_with("*")) {
    try {
      // Let's see if it's an address.
      FidoAddress route_address(r);
      return route_address == a ? positive : RouteMatch::no;
    } catch (const std::exception&) {
      // Not a valid address.
      VLOG(2) << "Malformed route (not a complete address): " << route;
      return RouteMatch::no;
    }
  }
  // Remove the trailing *
  r.pop_back();

  if (contains(r, ':') && r.ends_with("/")) {
    // We have a ZONE:NET/*
    r.pop_back();
    auto parts = SplitString(r, ":");
    if (parts.size() != 2) {
      VLOG(2) << "Malformed route: " << route;
      return RouteMatch::no;
    }
    const auto zone = to_number<uint16_t>(at(parts, 0));
    const auto net = to_number<uint16_t>(at(parts, 1));
    if (a.zone() == zone && a.net() == net) {
      return positive;
    }
  } else if (r.ends_with(":")) {
    // We have a ZONE:*
    r.pop_back();
    const auto zone = to_number<uint16_t>(r);
    if (a.zone() == zone) {
      return positive;
    }
  }

  return RouteMatch::no;
}

bool RoutesThroughAddress(const FidoAddress& a, const std::string& routes) {
  if (routes.empty()) {
    return false;
  }
  const auto rs = parse_routes(routes);
  auto ok = false;
  for (const auto& rr : rs) {
    auto m = matches_route(a, rr);
    if (m != RouteMatch::no) {
      // Ignore any no matches, return otherwise;
      if (m != RouteMatch::no) {
        ok = (m == RouteMatch::yes);
      }
    }
  }
  return ok;
}

std::optional<FidoAddress>
FindRouteToAddress(const FidoAddress& a,
                   const std::map<FidoAddress, fido_node_config_t>& node_configs_map) {

  for (const auto& nc : node_configs_map) {
    if (nc.first == a) {
      return a;
    }
    if (RoutesThroughAddress(a, nc.second.routes)) {
      return nc.first;
    }
  }
  return std::nullopt;
}

std::optional<FidoAddress> FindRouteToAddress(const FidoAddress& a, const FidoCallout& callout) {
  return FindRouteToAddress(a, callout.node_configs_map());
}

bool exists_bundle(const wwiv::sdk::Config& config, const Network& net) {
  const FtnDirectories dirs(config.root_directory(), net);
  return exists_bundle(dirs.inbound_dir());
}

bool exists_bundle(const std::filesystem::path& dir) {
  const std::vector<std::string> extensions{"su?", "mo?", "tu?", "we?", "th?", "fr?", "sa?", "pkt"};
  for (const auto& e : extensions) {
    {
      FindFiles ff(FilePath(dir, StrCat("*.", e)), FindFiles::FindFilesType::files);
      for (const auto& f : ff) {
        if (f.size > 0)
          return true;
      }
    }
    {
      FindFiles ff(FilePath(dir, StrCat("*.", ToStringUpperCase(e))), FindFiles::FindFilesType::files);
      for (const auto& f : ff) {
        if (f.size > 0)
          return true;
      }
    }
  }
  return false;
}

/**
 * Display ISO 8601 offset from UTC in timezone
 * (1 minute=1, 1 hour=100)
 * If timezone cannot be determined, no characters.
 */
std::string tz_offset_from_utc(const core::DateTime& dt) {
  auto z = dt.to_string("%z");
  if (z.empty()) {
    // who knows!
    return "0000";
  }
  if (z.front() == '+') {
    return z.substr(1);
  }
  return z;
}

// From file_manager.cpp
std::vector<fido_bundle_status_t> statuses{
    fido_bundle_status_t::crash, fido_bundle_status_t::normal, fido_bundle_status_t::direct,
    fido_bundle_status_t::immediate};

int ftn_bytes_waiting(const Network& net, const FidoAddress& dest) {
  const auto outbound_dir = FilePath(net.dir, net.fido.outbound_dir);
  auto size = 0;
  for (const auto& st : statuses) {
    const auto name = flo_name(dest, st);
    if (!File::Exists(FilePath(outbound_dir, name))) {
      continue;
    }
    LOG(INFO) << "Found file file: " << outbound_dir << "; name: " << name;
    const auto flo_path = FilePath(outbound_dir, name);
    FloFile flo(net, flo_path);
    if (!flo.Load()) {
      continue;
    }
    for (const auto& [flow_entry_name, _] : flo.flo_entries()) {
      File f(flow_entry_name);
      size += static_cast<int>(f.length());
    }
  }
  VLOG(2) << "ftn_bytes_waiting: size: " << size;
  return size;
}

} // namespace wwiv
