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
#include "bbs/chat_config.h"

#include "core/inifile.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/chat_line.h"
#include "sdk/instance.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

static std::string without_hash(const std::string& s) {
  return s.starts_with('#') ? s.substr(1) : s;
}

static char first_char(const std::string& s) { return s.empty() ? '\0' : s.front(); }

// Short names follow the rules for room names in MRC (Multi Relay Chat), so that
// a channel could be linked to a room there.
static std::string read_short_name(const IniFile& ini, const std::string& key) {
  constexpr size_t MAX_SHORT_NAME_LEN = 29;
  auto name = StringTrim(ini.value<std::string>(key));
  if (name.starts_with('#')) {
    name.erase(0, 1);
  }
  const auto valid = [](char c) { return c > ' ' && c < 127 && c != '#' && c != '|' && c != '~'; };
  // One that's only a number would be mistaken for the channel's number.
  if (!name.empty() && (name.size() > MAX_SHORT_NAME_LEN || !std::ranges::all_of(name, valid) ||
                        parse_number<int>(name))) {
    LOG(ERROR) << key << " in chat.ini isn't a short name for a channel: " << name;
    return {};
  }
  return name;
}

std::string ChatChannel::title() const {
  if (short_name.empty()) {
    return name;
  }
  return name == short_name ? StrCat("#", name) : StrCat("#", short_name, ", ", name);
}

ChatConfig::ChatConfig(const IniFile& ini)
    // No user has an SL of 256.
    : chatop_sl(ini.value<int>("CHATOP_SL", 256)),
      prompt_for_channel(ini.value<bool>("CH_PROMPT")) {
  for (auto num = 1; num <= MAX_CHAT_CHANNELS; num++) {
    const auto key = StrCat("CH", num);
    auto& c = channels.emplace_back();
    c.name = StringTrim(ini.value<std::string>(StrCat(key, "A")));
    c.sl = ini.value<int>(StrCat(key, "B"));
    c.ar = first_char(ini.value<std::string>(StrCat(key, "C")));
    if (c.ar == '0') {
      c.ar = 0;
    }
    c.sex = first_char(ini.value<std::string>(StrCat(key, "D"), "A"));
    c.min_age = ini.value<int>(StrCat(key, "E"));
    c.max_age = ini.value<int>(StrCat(key, "F"), 127);
    c.history_lines = chat_history_lines(ini, num);
    c.short_name = read_short_name(ini, StrCat(key, "H"));
    if (c.name.empty()) {
      c.name = c.short_name;
    }
  }
  // Everyone starts in channel 1, so there always is one.
  if (channels.front().name.empty()) {
    channels.front().name = "Channel 1";
  }
  while (channels.back().name.empty()) {
    channels.pop_back();
  }

  const auto num_actions = ini.value<int>("NUM_ACTIONS");
  for (auto i = 1; i <= num_actions; i++) {
    ChatAction action;
    action.needs_recipient = ini.value<int>(StrCat(i, "A")) != 0;
    action.word = ini.value<std::string>(StrCat(i, "B"));
    action.to_user = ini.value<std::string>(StrCat(i, "C"));
    action.to_others = ini.value<std::string>(StrCat(i, "E"));
    action.singular = ini.value<std::string>(StrCat(i, "F"));
    if (!action.word.empty()) {
      actions.push_back(std::move(action));
    }
  }
}

bool ChatConfig::HasChannel(int channel) const {
  return channel >= 1 && channel <= size_int(channels) && !channels[channel - 1].name.empty();
}

std::optional<int> ChatConfig::FindChannel(const std::string& text) const {
  if (const auto n = parse_number<int>(text)) {
    return HasChannel(*n) ? n : std::nullopt;
  }
  const auto word = without_hash(text);
  if (word.empty()) {
    return std::nullopt;
  }
  // Not from one loop, since a name may be the same as another's short name.
  for (const auto field : {&ChatChannel::short_name, &ChatChannel::name}) {
    for (auto channel = 1; channel <= size_int(channels); channel++) {
      // The sysop may have put a # in the full name too.
      if (iequals(without_hash(channels[channel - 1].*field), word)) {
        return channel;
      }
    }
  }
  const auto prefix = ToStringUpperCase(word);
  const auto matches = [&](const std::string& s) {
    return ToStringUpperCase(without_hash(s)).starts_with(prefix);
  };
  std::optional<int> found;
  for (auto channel = 1; channel <= size_int(channels); channel++) {
    const auto& c = channels[channel - 1];
    if (matches(c.short_name) || matches(c.name)) {
      if (found) {
        return std::nullopt;
      }
      found = channel;
    }
  }
  return found;
}

std::string expand_action(std::string_view text, const std::vector<std::string>& names) {
  std::string out;
  auto name = names.begin();
  for (;;) {
    const auto pos = text.find("%s");
    out += text.substr(0, pos);
    if (pos == std::string_view::npos) {
      return out;
    }
    if (name != names.end()) {
      out += *name++;
    }
    text.remove_prefix(pos + 2);
  }
}
