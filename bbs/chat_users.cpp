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
#include "bbs/chat_users.h"

#include "bbs/application.h"
#include "bbs/bbsutl.h"
#include "bbs/instmsg.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "sdk/instance.h"
#include "sdk/names.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <algorithm>
#include <expected>
#include <string>
#include <utility>
#include <vector>

using namespace wwiv::sdk;
using namespace wwiv::strings;

// The longest name that fits in userrec.
constexpr size_t MAX_NAME_LEN = 30;

int channel_loc(int channel) { return channel + INST_LOC_CH1 - 1; }

std::string format_names(const std::vector<std::string>& names) {
  std::string out;
  for (size_t i = 0; i < names.size(); i++) {
    if (i > 0) {
      out += i + 1 == names.size() ? " |#7and " : "|#7, ";
    }
    out += StrCat("|#1", names[i]);
  }
  return out;
}

std::pair<std::string, std::string> split_word(const std::string& s) {
  auto [word, rest] = SplitOnce(StringTrim(s), " ");
  return {word, StringTrim(rest)};
}

int ChatUsers::node() const { return app_.context().session_context().instance_number(); }

bool ChatUsers::Visible(const Instance& ir) const {
  return ir.online() && (!ir.invisible() || so());
}

bool ChatUsers::Occupied(int channel) const {
  for (auto i = 1; i <= num_instances(); i++) {
    if (i != node() && app_.instances().at(i).loc_code() == channel_loc(channel)) {
      return true;
    }
  }
  return false;
}

std::vector<std::string> ChatUsers::NamesIn(int channel) const {
  std::vector<std::string> names;
  for (auto i = 1; i <= num_instances(); i++) {
    const auto ir = app_.instances().at(i);
    if (i == node() || ir.loc_code() != channel_loc(channel) || (ir.invisible() && !so())) {
      continue;
    }
    if (const auto u = app_.users()->readuser(ir.user_number())) {
      names.push_back(properize(u->name()));
    }
  }
  return names;
}

std::expected<ChatRecipient, std::string> ChatUsers::FindNode(int n, int channel) const {
  if (n >= 1 && n <= num_instances()) {
    if (const auto ir = app_.instances().at(n); Visible(ir)) {
      if (channel != 0 && ir.loc_code() != channel_loc(channel)) {
        return std::unexpected("|#6That user is not in this chat channel.");
      }
      if (const auto u = app_.users()->readuser(ir.user_number())) {
        return ChatRecipient{{n, ir.user_number(), properize(u->name())}, {}};
      }
    }
  }
  return std::unexpected(fmt::format("|#6There is no user on instance {}.", n));
}

// Names can have spaces, so more than one run of words may match. A full name
// is used before the start of one, and a longer match before a shorter one. If
// it's the full name of someone who isn't here, a shorter match is somebody
// else, who mustn't get the message.
std::expected<ChatRecipient, std::string> ChatUsers::FindRecipient(const std::string& text,
                                                                  int channel) const {
  if (text.empty() || text.front() == ' ') {
    return std::unexpected("|#6Say who it's for.");
  }
  const auto [first, rest] = split_word(text);
  if (const auto n = parse_number<int>(first)) {
    auto to = FindNode(*n, channel);
    if (to) {
      to->text = rest;
    }
    return to;
  }

  std::vector<ChatUser> online;
  for (auto i = 1; i <= num_instances(); i++) {
    const auto ir = app_.instances().at(i);
    if (!Visible(ir) || (channel != 0 && ir.loc_code() != channel_loc(channel))) {
      continue;
    }
    if (const auto u = app_.users()->readuser(ir.user_number())) {
      online.push_back({i, ir.user_number(), properize(u->name())});
    }
  }

  // The runs of words that text starts with, and what follows each.
  std::vector<std::pair<std::string, std::string>> runs;
  for (auto [name, after] = split_word(text); name.size() <= MAX_NAME_LEN;) {
    runs.emplace_back(name, after);
    if (after.empty()) {
      break;
    }
    const auto [word, rest_of_line] = split_word(after);
    name = StrCat(name, " ", word);
    after = rest_of_line;
  }
  // Longest first.
  std::reverse(runs.begin(), runs.end());

  auto partial_end = runs.end();
  for (auto it = runs.begin(); it != runs.end(); ++it) {
    for (const auto& u : online) {
      if (iequals(u.name, it->first)) {
        return ChatRecipient{u, it->second};
      }
    }
    if (app_.names()->FindUser(it->first) != 0) {
      partial_end = it;
      break;
    }
  }

  std::vector<std::string> ambiguous;
  for (auto it = runs.begin(); it != partial_end && ambiguous.empty(); ++it) {
    const auto prefix = ToStringUpperCase(it->first);
    std::vector<ChatUser> matches;
    for (const auto& u : online) {
      if (ToStringUpperCase(u.name).starts_with(prefix)) {
        matches.push_back(u);
      }
    }
    if (matches.size() == 1) {
      return ChatRecipient{matches.front(), it->second};
    }
    for (const auto& u : matches) {
      ambiguous.push_back(u.name);
    }
  }

  if (!ambiguous.empty()) {
    return std::unexpected(
        StrCat("|#6More than one user matches that name: ", format_names(ambiguous)));
  }
  return std::unexpected(channel != 0 ? "|#6That user is not in this chat channel."
                                      : "|#6That user is not online.");
}
