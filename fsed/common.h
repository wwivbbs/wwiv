/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*              Copyright (C)2020-2022, WWIV Software Services            */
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
#ifndef INCLUDED_FSED_COMMON_H
#define INCLUDED_FSED_COMMON_H

#include "fsed/line.h"
#include "sdk/msgapi/hyphen_wrap.h"
#include <filesystem>
#include <string>
#include <vector>

namespace wwiv::fsed {

std::vector<line_t> read_file(const std::filesystem::path& path, int line_length);

// Builds an editor line from one saved message line: the line is soft-wrapped
// if it ends with ^A, and a hyphen-wrap mark (^C^F) just before that ^A is
// recorded on the line.
line_t line_from_saved_text(std::string text);

// ASCII letters and digits, and the CP437 accented letters (0x80-0x9A and
// 0xA0-0xA5, not the currency symbols at 0x9B-0x9F) along with sharp s
// (0xE1). Spelled out rather than using std::isalnum, which depends on the
// C locale. Same letters as the spell checker uses.
inline bool is_hyphen_word_char(char c) {
  if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
    return true;
  }
  const auto u = static_cast<unsigned char>(c);
  return (u >= 0x80 && u <= 0x9a) || (u >= 0xa0 && u <= 0xa5) || u == 0xe1;
}

// True if the space-delimited chunk ch(begin)..ch(end-1) looks like a URL,
// path, file or domain name, email address, or option, where a hyphen is
// part of the token and should not be a break point.
inline bool is_unbreakable_hyphen_chunk(const std::string& chunk) {
  // Options may be quoted or grouped: "--dry-run", '(--dry-run)', [--dry-run].
  // Skip leading and trailing quote and grouping characters before checking.
  const auto is_grouping = [](char c) {
    return c == '"' || c == '\'' || c == '`' || c == '(' || c == ')' || c == '[' || c == ']' ||
           c == '{' || c == '}' || c == '<' || c == '>';
  };
  auto begin = chunk.begin();
  auto end = chunk.end();
  while (begin != end && is_grouping(*begin)) {
    ++begin;
  }
  if (begin != end && *begin == '-') {
    // Options and flags: "-flag", "--dry-run", "-my-option".
    return true;
  }
  if (chunk.find("://") != std::string::npos || chunk.find('/') != std::string::npos ||
      chunk.find('\\') != std::string::npos || chunk.find('@') != std::string::npos ||
      chunk.find('_') != std::string::npos) {
    // URLs, paths, email addresses, identifiers.
    return true;
  }
  std::string lower;
  for (const auto c : chunk) {
    lower.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
  }
  if (lower.find("www.") != std::string::npos) {
    return true;
  }
  // A dot with a letter or digit on both sides: "example.com", "readme.txt".
  // A dot at the end of a sentence ("well-known.") does not count.
  for (std::string::size_type i = 1; i + 1 < chunk.size(); i++) {
    if (chunk[i] == '.' && is_hyphen_word_char(chunk[i - 1]) && is_hyphen_word_char(chunk[i + 1])) {
      return true;
    }
  }
  return false;
}

// True if a line may break right after the '-' at index i of the characters
// ch(0)..ch(n-1): the hyphen is inside a word ("well-known"), with a letter
// or digit (including CP437 accented letters) before it and, when there is a
// next character, after it. So "-flag", " -x", "word--word", ":-)", "(-5)"
// and "item- value" are not break points. Only '-' is a break point; '/',
// '.', and other punctuation are left alone. Hyphens inside a chunk that
// looks like a URL, path, file name, or option are not break points either.
template <typename F> bool is_hyphen_break(int i, int n, F ch) {
  if (i <= 0 || i >= n || ch(i) != '-') {
    return false;
  }
  if (!is_hyphen_word_char(ch(i - 1))) {
    return false;
  }
  if (i + 1 < n && !is_hyphen_word_char(ch(i + 1))) {
    return false;
  }
  const auto is_space = [&](int k) { return ch(k) == ' ' || ch(k) == '\t'; };
  auto begin = i;
  while (begin > 0 && !is_space(begin - 1)) {
    --begin;
  }
  auto end = i + 1;
  while (end < n && !is_space(end)) {
    ++end;
  }
  std::string chunk;
  for (auto k = begin; k < end; ++k) {
    chunk.push_back(ch(k));
  }
  return !is_unbreakable_hyphen_chunk(chunk);
}

// How many characters of cells, starting at pos, go on one line of at most
// width characters when cells[pos..] is longer than width. Breaks after the
// last space, tab, or in-word hyphen that fits, whichever comes last; a word
// with nowhere to break is split at width. Shared by typing reflow
// (FsedModel::reflow_paragraph) and spell-check replacement.
int wrap_take(const std::vector<cell_t>& cells, int pos, int width);

// True if the line cells[pos..pos+take-1] ends at an in-word hyphen break of
// cells, that is, wrap_take() broke after a hyphen rather than after a space
// or at the width. The caller records this as line_t::hyphen_wrapped().
bool ends_at_hyphen_break(const std::vector<cell_t>& cells, int pos, int take);

// True if a soft-wrapped line joins the next line with no space: the line is
// marked as a hyphen wrap and the next line has text.
bool hyphen_wrap_joins(const line_t& so_far, const std::vector<cell_t>& next);

}

#endif