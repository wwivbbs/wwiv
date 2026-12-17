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
#include <filesystem>
#include <vector>

namespace wwiv::fsed {

std::vector<line_t> read_file(const std::filesystem::path& path, int line_length);

// True if a line may break right after the '-' at index i of the characters
// ch(0)..ch(n-1): the hyphen is inside a word ("well-known"), not leading
// ("-flag", "-5", " -x") and not part of "--". Only '-' is a break point;
// '/', '.', and other punctuation are left alone so paths, URLs, and file
// names stay together.
template <typename F> bool is_hyphen_break(int i, int n, F ch) {
  if (i <= 0 || i >= n || ch(i) != '-') {
    return false;
  }
  const auto prev = ch(i - 1);
  if (prev == ' ' || prev == '\t' || prev == '-') {
    return false;
  }
  // "word--word": do not leave the second half starting with '-'. A hyphen
  // followed by a space or tab ("item- value") is not a break point either;
  // the break goes after that space, so the next line does not start with it.
  if (i + 1 < n) {
    const auto next = ch(i + 1);
    if (next == '-' || next == ' ' || next == '\t') {
      return false;
    }
  }
  return true;
}

// True if a soft-wrapped line ending with the characters so_far continues a
// hyphenated word on the next line, so the two pieces join with no space.
template <typename F> bool ends_with_hyphen_break(int so_far, F ch) {
  return so_far > 0 && is_hyphen_break(so_far - 1, so_far, ch);
}

// How many characters of cells, starting at pos, go on one line of at most
// width characters when cells[pos..] is longer than width. Breaks after the
// last space, tab, or in-word hyphen that fits, whichever comes last; a word
// with nowhere to break is split at width. Shared by typing reflow
// (FsedModel::reflow_paragraph) and spell-check replacement.
int wrap_take(const std::vector<cell_t>& cells, int pos, int width);

// True if no space belongs between a soft-wrapped line ending with so_far and
// the next line when the line ends with an in-word hyphen ("well-" / "known").
bool ends_with_hyphen_break(const std::vector<cell_t>& so_far);

// True if a soft-wrapped line ending with so_far and the continuation line
// next are one hyphenated word, so they join with no space: so_far ends with
// an in-word hyphen and next is not empty and does not start with '-'
// ("well-" / "-known" keeps its space, as "well- -known"). Same rule as the
// message reader (sdk/msgapi/parsed_message.cpp).
bool hyphen_wrap_joins(const std::vector<cell_t>& so_far, const std::vector<cell_t>& next);

}

#endif