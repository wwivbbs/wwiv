/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */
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
#include "sdk/irc_bridge.h"

#include "core/cp437.h"
#include "core/file.h"
#include "core/inifile.h"
#include "core/jsonfile.h"
#include "core/log.h"
#include "core/os.h"
#include "core/strings.h"
#include "sdk/instance_message.h"

#include <cctype>
#include <cereal/types/string.hpp>
#include <cereal/types/vector.hpp>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::sdk {

namespace {

// Three times as long as the bridge may take to update its status.
constexpr daten_t MAX_STATUS_AGE_SECONDS = 60;

constexpr int NUM_CHAT_CHANNELS = 10;

std::filesystem::path status_path(const Config& config) {
  return FilePath(irc_bridge_directory(config), "status.json");
}

bool make_bridge_directory(const Config& config) {
  std::error_code ec;
  std::filesystem::create_directories(irc_bridge_directory(config), ec);
  if (ec) {
    LOG(ERROR) << "Unable to create " << irc_bridge_directory(config) << ": " << ec.message();
    return false;
  }
  return true;
}

// Replaces path with temp. On Windows that fails while a node has path open to
// read it, which is never for long.
bool replace_file(const std::filesystem::path& temp, const std::filesystem::path& path) {
  constexpr auto MAX_TRIES = 100;
  std::error_code ec;
  for (auto i = 0; i < MAX_TRIES; i++) {
    std::filesystem::rename(temp, path, ec);
    // What Windows calls a sharing violation is this too.
    if (ec != std::errc::permission_denied) {
      break;
    }
    wwiv::os::sleep_for(std::chrono::milliseconds(10));
  }
  if (ec) {
    LOG(ERROR) << "Unable to replace " << path << ": " << ec.message();
  }
  return !ec;
}

// Between the prefix and the text of a line in a message. Neither can have one,
// since control characters are removed from both.
constexpr char PREFIX_END = '\n';

bool is_control(char c) {
  const auto u = static_cast<unsigned char>(c);
  return u < 32 || u == 127;
}

std::string remove_controls(const std::string& s) {
  std::string out;
  for (const auto c : s) {
    if (!is_control(c)) {
      out.push_back(c);
    }
  }
  return out;
}

// Skips up to max characters that pred accepts, returning how many it skipped.
template <typename Pred> size_t skip(const std::string& s, size_t& pos, size_t max, Pred pred) {
  size_t n = 0;
  while (n < max && pos < s.size() && pred(static_cast<unsigned char>(s[pos]))) {
    ++pos;
    ++n;
  }
  return n;
}

// Removes the color codes: a control character, then a foreground and maybe a
// comma and a background, each of up to digits characters.
std::string remove_irc_colors(const std::string& s) {
  constexpr char COLOR = 0x03;
  constexpr char HEX_COLOR = 0x04;
  std::string out;
  size_t pos = 0;
  while (pos < s.size()) {
    const auto c = s[pos++];
    if (c != COLOR && c != HEX_COLOR) {
      out.push_back(c);
      continue;
    }
    const size_t digits = c == COLOR ? 2 : 6;
    const auto pred = [c](unsigned char ch) {
      return c == COLOR ? std::isdigit(ch) != 0 : std::isxdigit(ch) != 0;
    };
    if (skip(s, pos, digits, pred) > 0 && pos + 1 < s.size() && s[pos] == ',' &&
        pred(static_cast<unsigned char>(s[pos + 1]))) {
      ++pos;
      skip(s, pos, digits, pred);
    }
  }
  return out;
}

} // namespace

template <class Archive> void serialize(Archive& ar, irc_bridge_status_t& s) {
  SERIALIZE(s, connected);
  SERIALIZE(s, updated);
  SERIALIZE(s, nicks);
}

irc_bridge_config_t load_irc_bridge_config(const IniFile& ini) {
  irc_bridge_config_t c;
  c.enabled = ini.value<bool>("ENABLED", false);
  c.chat_channel = ini.value<int>("CHAT_CHANNEL", 0);
  c.irc_channel = ini.value<std::string>("CHANNEL");
  c.server = ini.value<std::string>("SERVER");
  c.port = ini.value<int>("PORT", 6697);
  c.tls = ini.value<bool>("TLS", true);
  c.nick = ini.value<std::string>("NICK");
  c.password = ini.value<std::string>("PASSWORD");
  c.ca_file = ini.value<std::string>("CA_FILE");
  for (const auto ch : ini.value<std::string>("CERT_FINGERPRINT")) {
    // They're often written like AB:CD:EF.
    if (std::isxdigit(static_cast<unsigned char>(ch))) {
      c.cert_fingerprint.push_back(
          static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
  }
  if (c.enabled &&
      (c.chat_channel < 1 || c.chat_channel > NUM_CHAT_CHANNELS || c.irc_channel.empty())) {
    LOG(ERROR) << "The [IRC] section of chat.ini needs a CHAT_CHANNEL from 1 to "
               << NUM_CHAT_CHANNELS << " and a CHANNEL.";
    c.enabled = false;
  }
  return c;
}

std::filesystem::path chat_channel_lock_file(const std::filesystem::path& bbsdir, int channel) {
  return FilePath(bbsdir, StrCat("CHANNEL.", channel));
}

std::filesystem::path irc_bridge_directory(const Config& config) {
  return FilePath(config.datadir(), "irc");
}

bool save_irc_bridge_status(const Config& config, const irc_bridge_status_t& status) {
  if (!make_bridge_directory(config)) {
    return false;
  }
  auto s = status;
  const auto path = status_path(config);
  auto temp = path;
  temp.replace_extension(".new");
  if (!JsonFile(temp, "irc", s, 1).Save()) {
    return false;
  }
  // Replaces the old one, so that a reader never sees half of a file.
  return replace_file(temp, path);
}

irc_bridge_status_t load_irc_bridge_status(const Config& config) {
  irc_bridge_status_t s;
  try {
    if (!JsonFile(status_path(config), "irc", s, 1).Load()) {
      return {};
    }
  } catch (const std::exception& e) {
    LOG(ERROR) << "Unable to read the status of the IRC bridge: " << e.what();
    return {};
  }
  if (!s.connected || s.updated + MAX_STATUS_AGE_SECONDS < daten_t_now()) {
    return {};
  }
  for (auto& nick : s.nicks) {
    nick = irc_text_to_bbs(nick);
  }
  return s;
}

bool send_to_irc_bridge(const Config& config, int from_user, int from_instance,
                        const irc_line_t& line) {
  if (!make_bridge_directory(config)) {
    return false;
  }
  instance_message_t m{};
  m.message_type = instance_message_type_t::user;
  m.from_instance = from_instance;
  m.from_user = from_user;
  m.daten = daten_t_now();
  m.message = bbs_text_to_irc(line.prefix);
  m.message.push_back(PREFIX_END);
  m.message += bbs_text_to_irc(line.text);
  return send_message_to_directory(irc_bridge_directory(config), m);
}

std::vector<irc_line_t> read_lines_for_irc(const Config& config) {
  std::vector<irc_line_t> lines;
  for (const auto& m : read_messages_in_directory(irc_bridge_directory(config))) {
    const auto end = m.message.find(PREFIX_END);
    if (end == std::string::npos) {
      LOG(WARNING) << "Skipping a line for IRC that doesn't say who it's from.";
      continue;
    }
    lines.push_back({m.message.substr(0, end), m.message.substr(end + 1)});
  }
  return lines;
}

std::string bbs_text_to_irc(const std::string& text) {
  return cp437_to_utf8(remove_controls(stripcolors(text)));
}

std::string irc_text_to_bbs(const std::string& text) {
  auto out = remove_controls(utf8_to_cp437(remove_irc_colors(text)));
  // There's no way to escape a pipe, which may start a color, a macro or an
  // expression, so use the line drawing character that looks like one.
  for (auto& c : out) {
    if (c == '|') {
      c = '\xB3';
    }
  }
  return out;
}

} // namespace wwiv::sdk
