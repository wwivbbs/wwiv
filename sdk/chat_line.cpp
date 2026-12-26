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
#include "sdk/chat_line.h"

#include "core/cereal_utils.h"
#include "core/file.h"
#include "core/inifile.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"

#include <algorithm>
#include <cereal/archives/json.hpp>
#include <cereal/specialize.hpp>
#include <cereal/types/string.hpp>
#include <exception>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::strings;

CEREAL_SPECIALIZE_FOR_ALL_ARCHIVES(wwiv::sdk::chat_line_type_t,
                                   specialization::non_member_load_save_minimal);
CEREAL_SPECIALIZE_FOR_ALL_ARCHIVES(wwiv::sdk::chat_source_t,
                                   specialization::non_member_load_save_minimal);

namespace cereal {

template <class Archive>
std::string save_minimal(Archive const&, const wwiv::sdk::chat_line_type_t& t) {
  return to_enum_string<wwiv::sdk::chat_line_type_t>(t, {"message", "action", "notice", "whisper"});
}
template <class Archive>
void load_minimal(Archive const&, wwiv::sdk::chat_line_type_t& t, const std::string& s) {
  t = from_enum_string<wwiv::sdk::chat_line_type_t>(s, {"message", "action", "notice", "whisper"});
}

template <class Archive>
std::string save_minimal(Archive const&, const wwiv::sdk::chat_source_t& t) {
  return to_enum_string<wwiv::sdk::chat_source_t>(t, {"local", "irc", "remote_bbs"});
}
template <class Archive>
void load_minimal(Archive const&, wwiv::sdk::chat_source_t& t, const std::string& s) {
  t = from_enum_string<wwiv::sdk::chat_source_t>(s, {"local", "irc", "remote_bbs"});
}

template <class Archive> void serialize(Archive& ar, wwiv::sdk::chat_line_t& n) {
  SERIALIZE(n, type);
  SERIALIZE(n, when);
  SERIALIZE(n, from);
  SERIALIZE(n, source);
  SERIALIZE(n, text);
}

} // namespace cereal

namespace wwiv::sdk {

std::string chat_line_to_json(const chat_line_t& line) {
  std::ostringstream ss;
  {
    auto l = line;
    cereal::JSONOutputArchive ar(ss, cereal::JSONOutputArchive::Options::NoIndent());
    serialize(ar, l);
  }
  // Put it all on one line. The ones in the text are escaped already.
  auto json = ss.str();
  std::erase(json, '\n');
  return json;
}

std::optional<chat_line_t> chat_line_from_json(const std::string& json) {
  try {
    std::istringstream ss(json);
    cereal::JSONInputArchive ar(ss);
    chat_line_t line;
    serialize(ar, line);
    return line;
  } catch (const std::exception& e) {
    LOG(ERROR) << "Unable to read a line of chat: " << e.what();
    return std::nullopt;
  }
}

bool send_chat_line_to_node(const Config& config, int node, const chat_line_t& line, int from_user,
                            int from_node) {
  return send_instance_string(config, instance_message_type_t::chat, node, from_user, from_node,
                              chat_line_to_json(line));
}

std::filesystem::path chat_channel_lock_file(const std::filesystem::path& bbsdir, int channel) {
  return FilePath(bbsdir, StrCat("CHANNEL.", channel));
}

int chat_history_lines(const IniFile& ini, int channel) {
  constexpr auto DEFAULT_LINES = 200;
  constexpr auto MAX_LINES = 10000;
  const auto all = ini.value<int>("HISTORY_LINES", DEFAULT_LINES);
  // Like the rest of the channel's settings, CH1A to CH1F.
  return std::clamp(ini.value<int>(StrCat("CH", channel, "G"), all), 0, MAX_LINES);
}

std::filesystem::path chat_history_file(const Config& config, int channel) {
  return FilePath(FilePath(config.datadir(), "chat"), StrCat("ch", channel, ".log"));
}

static std::string read_all(File& file) {
  std::string text(static_cast<size_t>(std::max<File::size_type>(0, file.length())), '\0');
  file.Seek(0, File::Whence::begin);
  const auto num_read = file.Read(text.data(), static_cast<File::size_type>(text.size()));
  text.resize(static_cast<size_t>(std::max<File::size_type>(0, num_read)));
  return text;
}

// The last max lines of text.
static std::string_view last_lines(std::string_view text, int max) {
  auto pos = text.size();
  for (auto i = 0; i <= max; i++) {
    if (pos == 0) {
      return text;
    }
    pos = text.rfind('\n', pos - 1);
    if (pos == std::string_view::npos) {
      return text;
    }
  }
  return text.substr(pos + 1);
}

// One line of JSON for each line of chat. Opening the file locks out the other
// nodes and wwivd until it's closed.
static void add_to_history(const Config& config, int channel, const chat_line_t& line, int keep) {
  const auto path = chat_history_file(config, channel);
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  File file(path);
  if (const auto r = file.Open(File::modeBinary | File::modeReadWrite | File::modeCreateFile,
                               File::shareDenyReadWrite);
      !r) {
    LOG(ERROR) << "Unable to open " << path << ": " << r.error().message();
    return;
  }
  const auto text = StrCat(chat_line_to_json(line), "\n");
  const auto old = read_all(file);
  // Not each time, since it writes all of the file. Only once it has twice as
  // many lines as it keeps, written this way since keep * 2 could overflow.
  if ((std::ranges::count(old, '\n') + 1) / 2 < keep) {
    file.Seek(0, File::Whence::end);
    file.Write(text);
    return;
  }
  const auto all = StrCat(old, text);
  const std::string kept{last_lines(all, keep)};
  file.Seek(0, File::Whence::begin);
  file.Write(kept);
  file.set_length(static_cast<File::size_type>(kept.size()));
}

std::vector<chat_line_t> read_chat_history(const Config& config, int channel, int max) {
  std::vector<chat_line_t> lines;
  const auto path = chat_history_file(config, channel);
  if (max <= 0 || !File::Exists(path)) {
    return lines;
  }
  TextFile file(path, "rt");
  if (!file) {
    return lines;
  }
  // Not ReadLastLinesIntoVector, which cuts off lines longer than 1K.
  const auto all = file.ReadFileIntoString();
  for (const auto& json : SplitString(last_lines(all, max), "\n")) {
    if (auto line = chat_line_from_json(json)) {
      lines.push_back(std::move(*line));
    }
  }
  return lines;
}

void send_chat_line(const Config& config, int channel, const chat_line_t& line, int history_lines,
                    int from_user, int from_node) {
  if (history_lines > 0 && line.type != chat_line_type_t::notice &&
      !File::Exists(chat_channel_lock_file(config.root_directory(), channel))) {
    add_to_history(config, channel, line, history_lines);
  }
  // Read each time, since the nodes change it.
  Instances instances(config);
  for (const auto& ir : instances) {
    if (ir.node_number() > 0 && ir.node_number() != from_node && ir.online() &&
        ir.loc_code() == INST_LOC_CH1 + channel - 1) {
      send_chat_line_to_node(config, ir.node_number(), line, from_user, from_node);
    }
  }
}

} // namespace wwiv::sdk
