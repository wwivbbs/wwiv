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
#ifndef INCLUDED_BBS_CHAT_VIEW_H
#define INCLUDED_BBS_CHAT_VIEW_H

#include "sdk/chat_line.h"
#include <functional>
#include <string>

namespace wwiv::common {
class Input;
class Output;
} // namespace wwiv::common
namespace wwiv::sdk {
class User;
}

/** What a line of chat looks like to user, with color codes. */
std::string format_chat_line(const wwiv::sdk::chat_line_t& line, const wwiv::sdk::User& user);

/** Draws the chatroom and reads what the user types there. */
class ChatView {
public:
  virtual ~ChatView() = default;
  /** Shows a line from someone else. It may arrive while the user is typing. */
  virtual void Add(const wwiv::sdk::chat_line_t& line) = 0;
  /** Shows a line that the user just typed. */
  virtual void AddOwn(const wwiv::sdk::chat_line_t& line) = 0;
  /** Shows text that's only for this user, such as an error. */
  virtual void Notice(const std::string& text) = 0;
  /** Reads a line from the user. */
  virtual std::string ReadLine(const std::string& prompt) = 0;
  /** Has the user typed part of a line? */
  [[nodiscard]] virtual bool IsTyping() const = 0;
  /** Runs fn, which writes to the screen and may ask the user for something. */
  virtual void Run(const std::function<void()>& fn) = 0;
};

/** Chat that scrolls by, a line at a time. */
class LineChatView final : public ChatView {
public:
  LineChatView(wwiv::common::Output& out, wwiv::common::Input& in, const wwiv::sdk::User& user)
      : out_(out), in_(in), user_(user) {}

  void Add(const wwiv::sdk::chat_line_t& line) override;
  void AddOwn(const wwiv::sdk::chat_line_t& line) override;
  void Notice(const std::string& text) override;
  std::string ReadLine(const std::string& prompt) override;
  [[nodiscard]] bool IsTyping() const override;
  void Run(const std::function<void()>& fn) override { fn(); }

private:
  wwiv::common::Output& out_;
  wwiv::common::Input& in_;
  const wwiv::sdk::User& user_;
};

#endif
