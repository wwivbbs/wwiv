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
#ifndef INCLUDED_BBS_CHAT_CONFIG_H
#define INCLUDED_BBS_CHAT_CONFIG_H

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wwiv::core {
class IniFile;
}

// A channel, and what a user needs to enter it.
struct ChatChannel {
  std::string name;
  // One word, for /join and the top of the screen. It may be empty.
  std::string short_name;
  int sl{0};
  // AR letter, or 0 for none.
  char ar{0};
  // M, F or A(ll)
  char sex{0};
  int min_age{0};
  int max_age{0};
  // How much of what's said there to keep.
  int history_lines{0};

  // Like "#general, The Main Public Channel".
  [[nodiscard]] std::string title() const;
};

// A command that sends text to the channel, like /wave. Each %s in the text is
// replaced by the name of the user, then of the recipient.
struct ChatAction {
  bool needs_recipient{false};
  std::string word;
  // Only the user sees this.
  std::string to_user;
  std::string to_others;
  std::string singular;
};

struct ChatConfig {
  explicit ChatConfig(const wwiv::core::IniFile& ini);

  /**
   * Finds a channel by its number, its short name (with or without a #), its
   * name, or the start of either if no other one starts with that.
   */
  [[nodiscard]] std::optional<int> FindChannel(const std::string& text) const;

  /** Is there a channel with this number? */
  [[nodiscard]] bool HasChannel(int channel) const;

  // SL needed to enter secured channels and to skip the sex and age checks.
  int chatop_sl;
  bool prompt_for_channel;
  // Channel 1 is the first. Those without a name can't be used.
  std::vector<ChatChannel> channels;
  std::vector<ChatAction> actions;
};

/**
 * Replaces each %s in text with the next one of names. The text comes from
 * chat.ini, so it isn't used as a format string.
 */
[[nodiscard]] std::string expand_action(std::string_view text,
                                        const std::vector<std::string>& names);

#endif
