/**************************************************************************/
/*                                                                        */
/*                            WWIV Version 5                              */
/*             Copyright (C)2018-2022, WWIV Software Services             */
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
#include "sdk/msgapi/parsed_message.h"
#include "sdk/msgapi/hyphen_wrap.h"

#include "core/stl.h"
#include "core/strings.h"
#include "fmt/printf.h"
#include <cctype>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace wwiv::sdk::msgapi {

using namespace wwiv::stl;
using namespace wwiv::strings;

constexpr char CZ = 26;

std::vector<std::string> split_wwiv_style_message_text(const std::string& s, bool lf_ends_line) {
  auto temp(s);
  const auto cz_pos = temp.find(CZ);
  if (cz_pos != std::string::npos) {
    // We stop the message at control-Z if it exists.
    temp = temp.substr(0, cz_pos);
  }
  if (lf_ends_line) {
    // A \n that isn't next to a \r ends a line too (text with Unix line
    // endings); the \n of \r\n (or \n\r) is removed below.
    std::string fixed;
    fixed.reserve(temp.size());
    for (size_t i = 0; i < temp.size(); i++) {
      if (temp[i] == '\n' && (i == 0 || temp[i - 1] != '\r') &&
          (i + 1 == temp.size() || temp[i + 1] != '\r')) {
        fixed.push_back('\r');
      } else {
        fixed.push_back(temp[i]);
      }
    }
    temp = std::move(fixed);
  }
  // Instead of splitting on \r\n, we remove the \n and then
  // split on just \r.  This also is great that it handles
  // the cases where we end in only \r properly.
  temp.erase(std::remove(temp.begin(), temp.end(), 10), temp.end());
  // Use SplitString(..., false) so we don't skip blank lines.
  auto orig =  SplitString(temp, "\r", false);

  std::vector<std::string> out;
  std::string current_line;
  // True if the previous soft-wrapped line carried the hyphen-wrap marker.
  bool prev_hyphen = false;
  for (auto& l : orig) {
    if (l.empty()) {
      out.emplace_back("");
      continue;
    }
    if (l.back() == 0x01) { // ^A
      l.pop_back(); // remove trailing ^A
      const auto hyphen = strip_hyphen_wrap_marker(l);
      if (!current_line.empty() && current_line.back() != ' ' && !l.empty() && l.front() != ' ' &&
          !prev_hyphen) {
        // Make sure we have at least a space between lines. Fix #1498
        // Only a line saved with the hyphen-wrap marker continues a
        // hyphenated word on the next line with no space between the pieces.
        current_line.push_back(' ');
      }
      current_line.append(l);
      prev_hyphen = hyphen;
      continue;
    }
    if (current_line.empty()) {
      out.emplace_back(l);
    } else {
      if (!current_line.empty() && current_line.back() != ' ' && !l.empty() && l.front() != ' ' &&
          !prev_hyphen) {
        // Make sure we have at least a space between lines. Fix #1498
        // Only a line saved with the hyphen-wrap marker continues a
        // hyphenated word on the next line with no space between the pieces.
        current_line.push_back(' ');
      }
      out.emplace_back(current_line.append(l));
      current_line.clear();
    }
    prev_hyphen = false;
  }
  return out;
}

ParsedMessageText::ParsedMessageText(std::string control_char, const std::string& text,
                                     const splitfn& split_fn, std::string eol)
    : control_char_(std::move(control_char)),
      split_fn_(split_fn), eol_(std::move(eol)) {
  if (text.empty()) {
    return;
  }
  if (text.back() == CZ) {
    auto t = text;
    t.pop_back();
    lines_ = split_fn(t);
  } else {
    lines_ = split_fn(text);
  }
  // TODO, lines needs to be a structure that includes metadata
  // like  centered line, or soft-wrapped line.  WWIV and
  // FTN have different ways of soft-wrapping and need
  // to handle both.
}

ParsedMessageText::~ParsedMessageText() = default;

bool ParsedMessageText::add_control_line_after(const std::string& near_line,
                                               const std::string& line) {
  for (auto it = std::begin(lines_); it != std::end(lines_); ) {
    auto l = *it;
    if (!l.empty() && l.starts_with(control_char_)) {
      l = l.substr(control_char_.size());
      if (l.find(near_line) != std::string::npos) {
        // current item has it.
        if (it == lines_.end()) {
          // at the end of the list, add to the end.
          lines_.push_back(StrCat(control_char_, line));
        } else {
          // not at the end of the list, add it *after* the current item.
          ++it;
          lines_.insert(it, StrCat(control_char_, line));
        }
        return true;
      }
    }
    ++it;
  }
  return false;
}

bool ParsedMessageText::add_control_line(const std::string& line) {
  auto it = lines_.begin();
  auto found_control_line = false;
  while (it != lines_.end()) {
    auto l = *it;
    if (l.empty()) {
      ++it;
      continue;
    }
    if (l.starts_with(control_char_)) {
      found_control_line = true;
    } else if (found_control_line) {
      // We've seen control lines before, and now we don't.
      // Insert here so we're at the end of the control lines.
      lines_.insert(it, StrCat(control_char_, line));
      return true;
    }
    ++it;
  }
  lines_.push_back(StrCat(control_char_, line));
  return true;
}

bool ParsedMessageText::remove_control_line(const std::string& start_of_line) {
  for (auto it = std::begin(lines_); it != std::end(lines_);) {
    auto l = *it;
    if (!l.empty() && l.starts_with(control_char_)) {
      l = l.substr(control_char_.size());
      if (l.find(start_of_line) != std::string::npos) {
        it = lines_.erase(it);
        return true;
      }
    }
    ++it;
  }
  return false;
}


std::string ParsedMessageText::to_string() const {
  return JoinStrings(lines_, eol_) + static_cast<char>(CZ);
}

// Length of the WWIV heart (^Cn) or pipe (|#n / |nn) color code at s[i],
// or 0 if there is none.
static std::string::size_type color_code_length(const std::string& s, std::string::size_type i) {
  if (i >= s.size()) {
    return 0;
  }
  if (s[i] == 0x03 && i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1]))) {
    return 2;
  }
  if (s[i] == '|' && i + 2 < s.size() && s[i + 1] == '#' &&
      std::isdigit(static_cast<unsigned char>(s[i + 2]))) {
    return 3;
  }
  if (s[i] == '|' && i + 2 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1])) &&
      std::isdigit(static_cast<unsigned char>(s[i + 2]))) {
    return 3;
  }
  return 0;
}

// If text starts with a quote prefix, such as ">", "J>", "RF>", ">>",
// "FR)", or "FR]", possibly with leading spaces or WWIV color codes,
// returns that prefix as the wrapping code re-attributes it.  Otherwise
// returns an empty string.
//
// The prefix is the text from the first character that is not a leading space
// or tab up to the first quote marker (>, ), or ]), which must be within the
// first 10 characters.  Before the marker it may have only WWIV color codes
// and the initials: 0-4 initials before '>', where each initial is a letter,
// a digit, or a byte >= 0x80 (so "JQP>" and "S1>" count), and 1-2 letters
// before ')' or ']'.  A ')' or ']' must also be followed by a space, the end of the line,
// or a color code, so that "cook).", "(foo)", "[tag]", and bare ")" or "]"
// are not mistaken for quotes.  Words before the prefix, such as in
// "x > 5" or "We saw DM)", are not skipped.
static std::string quote_prefix(const std::string& text) {
  const auto quote_end = text.find_first_of(">)]");
  if (quote_end == std::string::npos) {
    return {};
  }
  // Skip leading spaces and tabs only.  The first non-blank character may be
  // the marker itself, as in "> quoted" or "  > quoted".
  const auto quote_start = text.find_first_not_of(" \t");
  if (quote_start == std::string::npos || quote_start > quote_end) {
    return {};
  }
  // The marker must be within the first 10 characters after the leading
  // blanks, so an indented quote with color codes, such as
  // " |11WvV|09>", is still recognized.
  if (quote_end - quote_start >= 10) {
    return {};
  }
  const auto possible_quote = text.substr(quote_start, quote_end - quote_start + 1);

  // Check the initials before the marker, skipping color codes.  The '>'
  // marker allows up to 4 initials that are letters, digits, or bytes >= 0x80,
  // while ')' and ']' keep the stricter rule of 1-2 letters.
  const auto angle = text[quote_end] == '>';
  auto initials = 0;
  for (std::string::size_type i = 0; i + 1 < possible_quote.size();) {
    if (const auto color_length = color_code_length(possible_quote, i); color_length > 0) {
      i += color_length;
      continue;
    }
    const auto c = static_cast<unsigned char>(possible_quote[i]);
    const auto is_initial = angle ? (std::isalpha(c) || std::isdigit(c) || c >= 0x80)
                                  : static_cast<bool>(std::isalpha(c));
    if (!is_initial || ++initials > (angle ? 4 : 2)) {
      return {};
    }
    ++i;
  }

  if (text[quote_end] != '>') {
    if (initials == 0) {
      return {};
    }
    const auto next = quote_end + 1;
    if (next < text.size() && text[next] != ' ' && color_code_length(text, next) == 0) {
      return {};
    }
  }
  return possible_quote;
}

// Returns the last WWIV heart (^Cn) or pipe (|#n / |nn) color code in s,
// or an empty string if none is present.
static std::string last_wwiv_color_code(const std::string& s) {
  std::string last;
  for (std::string::size_type i = 0; i < s.size();) {
    if (s[i] == 0x03 && i + 1 < s.size() &&
        std::isdigit(static_cast<unsigned char>(s[i + 1]))) {
      last = s.substr(i, 2);
      i += 2;
      continue;
    }
    if (s[i] == '|' && i + 2 < s.size() && s[i + 1] == '#' &&
        std::isdigit(static_cast<unsigned char>(s[i + 2]))) {
      last = s.substr(i, 3);
      i += 3;
      continue;
    }
    if (s[i] == '|' && i + 2 < s.size() &&
        std::isdigit(static_cast<unsigned char>(s[i + 1])) &&
        std::isdigit(static_cast<unsigned char>(s[i + 2]))) {
      last = s.substr(i, 3);
      i += 3;
      continue;
    }
    ++i;
  }
  return last;
}

static bool starts_with_wwiv_color(const std::string& s) {
  if (s.size() >= 2 && s[0] == 0x03 &&
      std::isdigit(static_cast<unsigned char>(s[1]))) {
    return true;
  }
  if (s.size() >= 3 && s[0] == '|' && s[1] == '#' &&
      std::isdigit(static_cast<unsigned char>(s[2]))) {
    return true;
  }
  if (s.size() >= 3 && s[0] == '|' &&
      std::isdigit(static_cast<unsigned char>(s[1])) &&
      std::isdigit(static_cast<unsigned char>(s[2]))) {
    return true;
  }
  return false;
}

// If the remainder of a wrapped line does not already start with a color
// code, put the color that was active at the wrap point back on it.  Quote
// wrapping copies the "RF>" prefix (and its ^C1/^C7 colors) onto the next
// line, but not the body color that followed the '>'.  Without this, the
// continuation is drawn in color 7 (the '>' color) instead of the body
// color (usually 5, or 0 for default text).
static void continue_color_after_wrap(std::string& remainder, const std::string& color) {
  if (color.empty() || starts_with_wwiv_color(remainder)) {
    return;
  }
  remainder = StrCat(color, remainder);
}

std::vector<std::string>
ParsedMessageText::to_lines(const parsed_message_lines_style_t& style) const {
  std::vector<std::string> out;
  for (auto l : lines_) {
    if (l.empty()) {
      out.emplace_back("");
      continue;
    }
    const auto is_control_line = l.starts_with(control_char_);
    if (!is_control_line) {
      std::string last_line;
      // The quote prefix belongs to the original line.  Detect it once, before
      // wrapping, so that a wrapped continuation such as "cook)." is never
      // mistaken for the start of a quoted line.
      const auto prefix = style.reattribute_quotes ? quote_prefix(l) : std::string();
      do {
        if (l == last_line) {
          // We have a loop!
          VLOG(1) << "LOOP on line: '" << l << "'";
          out.push_back(l.substr(0, style.line_length));
          break;
        }
        last_line = l;
        const auto size_wc = size_without_colors(l);
        if (size_wc <= style.line_length) {
          if (!prefix.empty()) {
            // If we already have quote line here and we are reattributing them,
            // then clean up any space in front of it.
            StringTrimBegin(&l);
          }
          out.push_back(l);
          break;
        }
        // We have a long line
        auto pos = style.line_length;
        while (pos > 0 && l[pos] > 32) {
          pos--;
        }
        if (pos == 0) {
          pos = style.line_length;
        }
        if (pos < 16) {
          // We have nothing useful here.  Just dump what we can of L
          VLOG(1) << "LOOP (<16) on line: '" << l << "'";
          out.push_back(l.substr(0, style.line_length));
          break;
        }
        // Don't split a heart color code (^C + digit) at the wrap point.
        if (pos > 0 && l[pos - 1] == 0x03) {
          --pos;
        }
        auto subset_of_l = l.substr(0, pos);
        l = l.substr(pos);
        if (!l.empty() && l.front() == ' ') {
          // Trim any leading space char that may have been wrapped from last line.
          l = l.substr(1);
        }
        // Color active at the end of the first segment, to re-apply after
        // the wrap (and after any reattributed "XX> " prefix).
        const auto color_to_continue = last_wwiv_color_code(subset_of_l);
        auto reattributed = false;
        if (!prefix.empty()) {
          // Re-attribute the quote by adding its prefix to the wrapped line.
          // Put the body color after the prefix.  The prefix already starts
          // with ^C1, so prepending the color to the whole line would be a
          // no-op (or leave the text in color 7 from the '>').
          if (!color_to_continue.empty() && !starts_with_wwiv_color(l)) {
            l = StrCat(prefix, " ", color_to_continue, l);
          } else {
            l = StrCat(prefix, " ", l);
          }
          reattributed = true;
          // Remove any space from before the non-wrapped line so it matches.
          StringTrimBegin(&subset_of_l);
        }
        if (!reattributed) {
          continue_color_after_wrap(l, color_to_continue);
        }
        if (style.add_wrapping_marker) {
          // A ^A at the end of the line means it was soft wrapped.
          out.push_back(fmt::sprintf("%s%c", subset_of_l, 0x01));
        } else {
          out.push_back(subset_of_l);
        }
      } while (true);
      continue;
    }
    switch (style.ctrl_lines) {
    case control_lines_t::control_lines:
      out.push_back(l);
      break;
    case control_lines_t::control_lines_masked: {
      auto s{l};
      StringReplace(&s, control_char_, "@");
      out.push_back(s);
    } break;
    case control_lines_t::no_control_lines:
      if (!is_control_line) {
        out.push_back(l);
      }
      break;
    default:
      out.push_back(l);
    }
  }
  return out;
}

WWIVParsedMessageText::WWIVParsedMessageText(const std::string& text)
    : ParsedMessageText("\004"
                        "0",
                        text,
                        [](const std::string& s) { return split_wwiv_style_message_text(s, true); },
                        "\r\n") {}
  
WWIVParsedMessageText::~WWIVParsedMessageText() = default;

FTNParsedMessageText::FTNParsedMessageText(const std::string& text)
    : ParsedMessageText("\001", text,
                        [](const std::string& s) { return split_wwiv_style_message_text(s, false); },
                        "\r") {}

FTNParsedMessageText::~FTNParsedMessageText() = default;

} // namespace wwiv
