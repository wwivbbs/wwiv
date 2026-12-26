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
#include "core/strings.h"
#include "sdk/chat_line.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

static char first_char(const std::string& s) { return s.empty() ? '\0' : s.front(); }

ChatConfig::ChatConfig(const IniFile& ini)
    // No user has an SL of 256.
    : chatop_sl(ini.value<int>("CHATOP_SL", 256)),
      prompt_for_channel(ini.value<bool>("CH_PROMPT")) {
  auto num = 0;
  for (auto& c : channels) {
    const auto key = StrCat("CH", ++num);
    c.name = StringTrim(ini.value<std::string>(StrCat(key, "A")));
    c.sl = ini.value<int>(StrCat(key, "B"));
    c.ar = first_char(ini.value<std::string>(StrCat(key, "C")));
    if (c.ar == '0') {
      c.ar = 0;
    }
    c.sex = first_char(ini.value<std::string>(StrCat(key, "D")));
    c.min_age = ini.value<int>(StrCat(key, "E"));
    c.max_age = ini.value<int>(StrCat(key, "F"));
    c.history_lines = chat_history_lines(ini, num);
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

std::optional<int> ChatConfig::FindChannel(const std::string& text) const {
  if (const auto n = parse_number<int>(text)) {
    return *n >= 1 && *n <= NUM_CHANNELS ? n : std::nullopt;
  }
  const auto prefix = ToStringUpperCase(text);
  std::optional<int> found;
  auto matches = 0;
  for (auto channel = 1; channel <= NUM_CHANNELS; channel++) {
    const auto name = ToStringUpperCase(channels[channel - 1].name);
    if (name == prefix) {
      return channel;
    }
    if (name.starts_with(prefix)) {
      found = channel;
      matches++;
    }
  }
  return matches == 1 ? found : std::nullopt;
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
