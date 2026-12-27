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

#include "common/full_screen.h"
#include "sdk/chat_line.h"
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace wwiv::common {
class Input;
class InputLineEditor;
class Output;
} // namespace wwiv::common
namespace wwiv::sdk {
class User;
}

/** What a line of chat looks like to user, with color codes. */
std::string format_chat_line(const wwiv::sdk::chat_line_t& line, const wwiv::sdk::User& user);

/**
 * Wraps text to rows of up to width, between words where it can. Each row starts
 * with the color codes it needs to be drawn on its own.
 */
std::vector<std::string> wrap_chat_line(const std::string& text, int width);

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
  /**
   * Runs fn, which writes to the screen and may ask the user for something.
   * pause is false if there's nothing left to read once it's done.
   */
  virtual void Run(const std::function<void()>& fn, bool pause = true) = 0;
  /** Sets the name of the channel to show. */
  virtual void SetTitle(const std::string& title) = 0;
  /** Can the user go back to lines that aren't on the screen anymore? */
  [[nodiscard]] virtual bool scrolls_back() const = 0;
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
  void Run(const std::function<void()>& fn, bool) override { fn(); }
  void SetTitle(const std::string&) override {}
  [[nodiscard]] bool scrolls_back() const override { return false; }

private:
  wwiv::common::Output& out_;
  wwiv::common::Input& in_;
  const wwiv::sdk::User& user_;
};

/**
 * Chat with the conversation in the middle of the screen, and what the user is
 * typing below it. Nothing is drawn until the first ReadLine.
 */
class FullChatView final : public ChatView {
public:
  /** Is there enough room for it on the user's screen? */
  static bool Fits(const wwiv::common::Output& out, const wwiv::sdk::User& user);

  FullChatView(wwiv::common::Output& out, wwiv::common::Input& in, const wwiv::sdk::User& user);
  ~FullChatView() override;

  void Add(const wwiv::sdk::chat_line_t& line) override;
  void AddOwn(const wwiv::sdk::chat_line_t& line) override { Add(line); }
  void Notice(const std::string& text) override;
  std::string ReadLine(const std::string& prompt) override;
  [[nodiscard]] bool IsTyping() const override;
  void Run(const std::function<void()>& fn, bool pause) override;
  void SetTitle(const std::string& title) override;
  [[nodiscard]] bool scrolls_back() const override { return true; }

private:
  // A character of the input area, and its color.
  typedef std::pair<char, uint8_t> InputCell;

  // Draws what has changed since the last time, and puts the cursor where the
  // user is typing.
  void Draw();
  void DrawHeader();
  void DrawBody();
  void DrawStatus();
  void DrawInput();
  // Draws all of it again.
  void Redraw();
  // Moves back (if it's negative) or forward in the conversation.
  void Scroll(int num_rows);
  // Forgets the lines in unread_ that are on the screen now, or were dropped.
  void PruneUnread();
  [[nodiscard]] int last_top() const;
  // How many characters fit on a row. The last column isn't used, since the
  // cursor may wrap after it.
  [[nodiscard]] int columns() const { return fs_.screen_width() - 1; }

  wwiv::common::Output& out_;
  wwiv::common::Input& in_;
  const wwiv::sdk::User& user_;
  wwiv::common::FullScreenView fs_;
  std::string title_;

  // The conversation, wrapped to the screen.
  std::vector<std::string> rows_;
  // The first of rows_ that's shown.
  int top_{0};
  // The first row of each line that came while the user was scrolled back, and
  // that they haven't seen yet.
  std::vector<int> unread_;

  // Only while the user is typing.
  const wwiv::common::InputLineEditor* editor_{nullptr};
  std::string prompt_;

  // What's on the screen now.
  bool drawn_{false};
  std::vector<std::string> drawn_rows_;
  std::string drawn_status_;
  std::vector<InputCell> drawn_input_;
};

#endif
