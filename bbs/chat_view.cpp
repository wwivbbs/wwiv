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
#include "common/output.h"
#include "core/datetime.h"
#include "core/scope_exit.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "sdk/user.h"

#include <array>
#include <cctype>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

namespace {

constexpr int MAX_LINE_LEN = 255;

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

} // namespace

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
  {
    // Others wrote this, so it may only have colors in it.
    const auto saved_mci = out_.mci_enabled();
    out_.disable_mci();
    ScopeExit at_exit([&] { out_.set_mci_enabled(saved_mci); });
    out_.pl(text);
  }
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
