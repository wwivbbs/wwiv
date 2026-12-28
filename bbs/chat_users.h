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
#ifndef INCLUDED_BBS_CHAT_USERS_H
#define INCLUDED_BBS_CHAT_USERS_H

#include <expected>
#include <string>
#include <utility>
#include <vector>

class Application;
namespace wwiv::sdk {
class Instance;
}

/** Someone who's online, and the node they're on. */
struct ChatUser {
  int node;
  int user_number;
  std::string name;

  [[nodiscard]] bool SameAs(const ChatUser& o) const {
    return node == o.node && user_number == o.user_number;
  }
};

/** Who a command is for, and the text after the name. */
struct ChatRecipient {
  ChatUser user;
  std::string text;
};

/** Finds who's online, as far as the user of this node may know. */
class ChatUsers {
public:
  explicit ChatUsers(Application& app) : app_(app) {}

  /** Is someone online on this node? */
  [[nodiscard]] bool Visible(const wwiv::sdk::Instance& ir) const;
  /**
   * Is anyone on another node in channel? Unlike NamesIn, this counts invisible
   * users even if this user may not know about them.
   */
  [[nodiscard]] bool Occupied(int channel) const;
  /** The names of the other users in channel. */
  [[nodiscard]] std::vector<std::string> NamesIn(int channel) const;
  /**
   * Finds the user that text starts with, which is a node number, a name, or
   * enough of the start of a name to tell it from the others. They have to be
   * in channel, unless it's 0. If there's none, the error is what to tell the
   * user.
   */
  [[nodiscard]] std::expected<ChatRecipient, std::string> FindRecipient(const std::string& text,
                                                                        int channel) const;

private:
  [[nodiscard]] std::expected<ChatRecipient, std::string> FindNode(int n, int channel) const;
  [[nodiscard]] int node() const;

  Application& app_;
};

/** Where a user is (instancerec::loc) when they're in channel. */
[[nodiscard]] int channel_loc(int channel);

/** Displays names like "A, B and C". */
[[nodiscard]] std::string format_names(const std::vector<std::string>& names);

/** Splits off the first word, returning it and what follows it. */
[[nodiscard]] std::pair<std::string, std::string> split_word(const std::string& s);

#endif
