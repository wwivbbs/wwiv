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
#include "bbs/chat_view.h"

#include "common/input.h"
#include "common/input_line_editor.h"
#include "common/output.h"
#include "core/datetime.h"
#include "core/scope_exit.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "local_io/keycodes.h"
#include "sdk/user.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::local::io;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

namespace {

constexpr int MAX_LINE_LEN = 255;

// The rows that FullChatView has for the channel's name, and for typing.
constexpr int HEADER_ROWS = 1;
constexpr int INPUT_ROWS = 2;
// How far back FullChatView can go.
constexpr int MAX_ROWS = 2000;

// Always the same one for a name, so that each person is easy to follow.
std::string name_color(const std::string& name) {
  static constexpr std::array<const char*, 6> colors{"|09", "|10", "|11", "|12", "|13", "|14"};
  unsigned hash = 0;
  for (const auto c : name) {
    hash = hash * 31 + static_cast<unsigned>(std::tolower(static_cast<unsigned char>(c)));
  }
  return colors[hash % colors.size()];
}

std::string format_time(daten_t when, bool twentyfour_clock) {
  const auto dt = DateTime::from_daten(when);
  if (twentyfour_clock) {
    return dt.to_string("%H:%M");
  }
  return ToStringLowerCase(dt.to_string("%I:%M%p"));
}

// The length of the color code at pos: |#1, |15 or ^C1. 0 if there isn't one.
std::string::size_type color_code_len(const std::string& s, std::string::size_type pos) {
  const auto is_digit = [&](std::string::size_type i) {
    return i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]));
  };
  if (s[pos] == '|' && is_digit(pos + 2) && (s[pos + 1] == '#' || is_digit(pos + 1))) {
    return 3;
  }
  return s[pos] == '\x03' && is_digit(pos + 1) ? 2 : 0;
}

// Shows text that others wrote, so only colors work in it. The rest of what
// outstr handles, like |[2J to clear the screen, is shown as it is.
void out_chat_text(Output& out, const std::string& text) {
  for (std::string::size_type i = 0; i < text.size();) {
    if (const auto len = color_code_len(text, i)) {
      out.outstr(text.substr(i, len));
      i += len;
      continue;
    }
    const auto ch = text[i++];
    // Controls like ESC may move the cursor too.
    if (static_cast<unsigned char>(ch) >= ' ' || ch == '\r' || ch == '\n' || ch == '\t') {
      out.outchr(ch, true);
    }
  }
  out.flush();
}

// The color codes that are in effect at some point of a text.
class ActiveColors {
public:
  void Add(const std::string& code) {
    if (code[0] != '|' || code[1] == '#') {
      // Sets both the foreground and the background.
      user_color_ = code;
      foreground_.clear();
      background_.clear();
    } else if (to_number<int>(code.substr(1)) < 16) {
      foreground_ = code;
    } else {
      background_ = code;
    }
  }
  [[nodiscard]] std::string str() const { return StrCat(user_color_, foreground_, background_); }

private:
  std::string user_color_;
  std::string foreground_;
  std::string background_;
};

// Like fullscreen_length_for_user_lines in fsed: 25 lines has always meant 24,
// since the local screen has a status line. The local screen may also be smaller
// than the one in the user's settings.
int full_screen_length(const Output& out, const User& user) {
  const auto lines = std::min<int>(user.screen_lines(), out.sess().num_screen_lines());
  return lines >= 25 ? lines - 1 : lines;
}

} // namespace

std::vector<std::string> wrap_chat_line(const std::string& text, int width) {
  std::vector<std::string> rows;
  std::string row;
  auto row_width = 0;
  // The color codes so far that still matter, now and after the last space.
  ActiveColors color;
  ActiveColors color_at_space;
  // Where the text after the last space in row starts.
  std::string::size_type after_space = 0;

  for (std::string::size_type i = 0; i < text.size();) {
    if (const auto len = color_code_len(text, i)) {
      const auto code = text.substr(i, len);
      row += code;
      color.Add(code);
      i += len;
      continue;
    }
    const auto ch = text[i++];
    if (row_width == width) {
      std::string next;
      if (ch != ' ' && after_space > 0) {
        next = StrCat(color_at_space.str(), row.substr(after_space));
        row.resize(after_space - 1);
      } else {
        next = color.str();
      }
      rows.push_back(row);
      row = next;
      row_width = size_without_colors(row);
      after_space = 0;
      if (ch == ' ') {
        continue;
      }
    }
    row.push_back(ch);
    ++row_width;
    if (ch == ' ') {
      after_space = row.size();
      color_at_space = color;
    }
  }
  rows.push_back(row);
  return rows;
}

std::string format_chat_line(const chat_line_t& line, const User& user) {
  const auto time = StrCat("|#9", format_time(line.when, user.twentyfour_clock()), " ");
  const auto color = name_color(line.from);
  const auto name = line.source == chat_source_t::irc ? StrCat(line.from, "@irc") : line.from;
  switch (line.type) {
  case chat_line_type_t::message:
    return StrCat(time, color, "<", name, ">|#1 ", line.text);
  case chat_line_type_t::whisper:
    return StrCat(time, "|#6[from ", name, "]|#1 ", line.text);
  case chat_line_type_t::action:
  case chat_line_type_t::notice:
    break;
  }
  const auto* text_color = line.type == chat_line_type_t::action ? "|#1" : "|#9";
  if (!line.from.empty() && line.text.starts_with(line.from)) {
    return StrCat(time, "* ", color, name, text_color, line.text.substr(line.from.size()));
  }
  return StrCat(time, "* ", text_color, line.text);
}

void LineChatView::Add(const chat_line_t& line) { Notice(format_chat_line(line, user_)); }

void LineChatView::AddOwn(const chat_line_t& line) {
  // Without ANSI, what they typed is still on the screen.
  if (user_.ansi() || line.type != chat_line_type_t::message) {
    Add(line);
  }
}

void LineChatView::Notice(const std::string& text) {
  // Replaces what they're typing, which is then drawn again below it.
  const auto typed = out_.SaveCurrentLine();
  out_.ansic(0);
  if (user_.ansi()) {
    out_.clear_whole_line();
  } else {
    while (out_.wherex() > 0) {
      out_.bs();
    }
  }
  out_chat_text(out_, text);
  out_.nl();
  out_.ansic(0);
  out_.RestoreCurrentLine(typed);
}

std::string LineChatView::ReadLine(const std::string& prompt) {
  out_.outstr(StrCat("|#9", prompt, "|#1"));
  if (!user_.ansi()) {
    return in_.input_text("", false, MAX_LINE_LEN);
  }
  const auto line = in_.input_text(MAX_LINE_LEN);
  // The conversation shows it, so take it away here.
  out_.Up(1);
  out_.clear_whole_line();
  return line;
}

bool LineChatView::IsTyping() const { return in_.has_typed(); }

bool FullChatView::Fits(const Output& out, const User& user) {
  return out.screen_width() >= 40 && full_screen_length(out, user) >= 12;
}

FullChatView::FullChatView(Output& out, Input& in, const User& user)
    : out_(out), in_(in), user_(user),
      fs_(out, in, HEADER_ROWS, out.screen_width(), full_screen_length(out, user), INPUT_ROWS) {}

FullChatView::~FullChatView() {
  if (drawn_) {
    out_.cls();
  }
}

void FullChatView::Add(const chat_line_t& line) { Notice(format_chat_line(line, user_)); }

void FullChatView::Notice(const std::string& text) {
  const auto at_end = top_ == last_top();
  const auto rows = wrap_chat_line(text, columns());
  if (!at_end) {
    unread_.push_back(size_int(rows_));
  }
  rows_.insert(rows_.end(), rows.begin(), rows.end());
  if (const auto extra = size_int(rows_) - MAX_ROWS; extra > 0) {
    rows_.erase(rows_.begin(), rows_.begin() + extra);
    top_ = std::max(0, top_ - extra);
    for (auto& row : unread_) {
      row -= extra;
    }
    PruneUnread();
  }
  if (at_end) {
    top_ = last_top();
  }
  // Otherwise ReadLine draws it, all at once if there's more, like a history.
  if (editor_) {
    Draw();
  }
}

void FullChatView::SetTitle(const std::string& title) {
  title_ = title;
  if (drawn_) {
    DrawHeader();
  }
}

int FullChatView::last_top() const { return std::max(0, size_int(rows_) - fs_.message_height()); }

void FullChatView::Scroll(int num_rows) {
  top_ = std::clamp(top_ + num_rows, 0, last_top());
  PruneUnread();
}

void FullChatView::PruneUnread() {
  std::erase_if(unread_, [this](int row) { return row < top_ + fs_.message_height(); });
}

void FullChatView::Redraw() {
  drawn_ = false;
  Draw();
}

void FullChatView::Draw() {
  if (!drawn_) {
    out_.cls();
    fs_.DrawTopBar();
    DrawHeader();
    drawn_rows_.assign(fs_.message_height(), "");
    drawn_status_.clear();
    fs_.DrawBottomBar("");
    drawn_input_.assign(columns() * INPUT_ROWS, {' ', user_.color(0)});
    drawn_ = true;
  }
  DrawBody();
  DrawStatus();
  DrawInput();
}

void FullChatView::DrawHeader() {
  static const std::string help{"/help for help"};
  out_.goxy(1, 1);
  out_.ansic(0);
  out_.outstr(StrCat("|#1", trim_to_size_ignore_colors(title_, columns() - ssize(help) - 2)));
  out_.clreol();
  out_.goxy(columns() - ssize(help) + 1, 1);
  out_.outstr(StrCat("|#9", help));
}

void FullChatView::DrawBody() {
  for (auto i = 0; i < size_int(drawn_rows_); i++) {
    const auto row = top_ + i < size_int(rows_) ? rows_[top_ + i] : "";
    if (row == drawn_rows_[i]) {
      continue;
    }
    out_.goxy(1, fs_.lines_start() + i);
    out_.ansic(0);
    out_chat_text(out_, row);
    out_.ansic(0);
    out_.clreol();
    drawn_rows_[i] = row;
  }
}

void FullChatView::DrawStatus() {
  std::string status;
  if (!unread_.empty()) {
    status = fmt::format("{} new, PgDn to see", unread_.size());
  } else if (top_ < last_top()) {
    status = "PgDn for newer";
  } else if (top_ > 0) {
    status = "PgUp for older";
  }
  if (status != drawn_status_) {
    fs_.DrawBottomBar(status);
    drawn_status_ = status;
  }
}

void FullChatView::DrawInput() {
  const auto text_color = user_.color(1);
  std::vector<InputCell> cells(drawn_input_.size(), {' ', text_color});
  auto cursor = 0;
  if (editor_) {
    const auto start = ssize(prompt_);
    for (auto i = 0; i < start; i++) {
      cells[i] = {prompt_[i], user_.color(9)};
    }
    for (auto i = 0; i < editor_->width(); i++) {
      if (const auto c = editor_->cell(i); c.kind == InputLineEditor::CellKind::text) {
        cells[start + i].first = c.ch;
      } else if (c.kind != InputLineEditor::CellKind::empty) {
        cells[start + i] = {c.ch, user_.color(5)};
      }
    }
    cursor = std::min(start + editor_->cursor_cell(), size_int(cells) - 1);
  }

  const auto go = [this](int i) {
    out_.goxy(i % columns() + 1, fs_.command_line() + i / columns());
  };
  // Where the last character left the cursor.
  auto next = -1;
  // Only the background of a space shows.
  const auto same = [](const InputCell& a, const InputCell& b) {
    return a == b ||
           (a.first == ' ' && b.first == ' ' && (a.second & 0xf0) == (b.second & 0xf0));
  };
  for (auto i = 0; i < size_int(cells); i++) {
    if (same(cells[i], drawn_input_[i])) {
      continue;
    }
    if (i != next || i % columns() == 0) {
      go(i);
    }
    out_.setc(cells[i].second);
    out_.outchr(cells[i].first);
    next = i + 1;
  }
  drawn_input_ = cells;
  go(cursor);
}

std::string FullChatView::ReadLine(const std::string& prompt) {
  prompt_ = trim_to_size(prompt, columns());
  const auto width = std::min(MAX_LINE_LEN, columns() * INPUT_ROWS - ssize(prompt_));
  InputLineEditor ed("", MAX_LINE_LEN, width, InputMode::MIXED, true);
  editor_ = &ed;
  // For CTRL-R, and keys like CTRL-T that write over the screen. Those need a
  // pause, or what they show would be gone at once.
  out_.set_line_redrawer([this](bool in_place) {
    if (!in_place) {
      out_.pausescr();
    }
    Redraw();
  });
  ScopeExit at_exit([this] {
    out_.set_line_redrawer({});
    editor_ = nullptr;
  });

  const auto on_timeout = [this](Input::bgetch_timeout_status_t status, int seconds) {
    if (status == Input::bgetch_timeout_status_t::WARNING) {
      fs_.PrintTimeoutWarning(seconds);
    } else if (status == Input::bgetch_timeout_status_t::CLEAR) {
      Redraw();
    }
  };

  while (!out_.sess().hangup()) {
    Draw();
    switch (const auto key = in_.bgetch_event(Input::numlock_status_t::NUMBERS, on_timeout); key) {
    case COMMAND_PAGEUP:
      Scroll(-fs_.message_height());
      break;
    case COMMAND_PAGEDN:
      Scroll(fs_.message_height());
      break;
    case COMMAND_UP:
      Scroll(-1);
      break;
    case COMMAND_DOWN:
      Scroll(1);
      break;
    // The rest are the keys that Input::Input1 has.
    case CX:
    case ESC:
      ed.clear();
      break;
    case COMMAND_LEFT:
    case CS:
      ed.left();
      break;
    case COMMAND_RIGHT:
    case CD:
      ed.right();
      break;
    case COMMAND_HOME:
    case CA:
    case CW:
      ed.home();
      break;
    case COMMAND_END:
    case CE:
    case CP:
      ed.end();
      break;
    case COMMAND_INSERT:
      ed.toggle_insert();
      break;
    case COMMAND_DELETE:
    case CG:
      ed.del();
      break;
    case BACKSPACE:
      ed.backspace();
      break;
    case RETURN:
      // Then what they said, or the answer to a command, is on the screen.
      Scroll(size_int(rows_));
      return ed.text();
    default:
      if (key > 31 && key < 255) {
        ed.type(static_cast<unsigned char>(key));
      }
      break;
    }
  }
  return {};
}

bool FullChatView::IsTyping() const { return editor_ && !editor_->text().empty(); }

void FullChatView::Run(const std::function<void()>& fn, bool pause) {
  out_.cls();
  drawn_ = false;
  fn();
  if (pause && !out_.sess().hangup()) {
    out_.nl();
    out_.pausescr();
  }
}
