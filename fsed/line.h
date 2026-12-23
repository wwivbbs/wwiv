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
#ifndef INCLUDED_FSED_LINE_H
#define INCLUDED_FSED_LINE_H

#include <vector>
#include <string>

namespace wwiv::fsed {

enum class line_add_result_t { needs_redraw, no_redraw, error };
enum class ins_ovr_mode_t { ins, ovr };

class cell_t {
public:
  cell_t(int co, char cc) : wwiv_color(co), ch(cc) {}
  int wwiv_color{0};
  char ch{0};
};

enum class line_color_code_format_t { heart, pipe };

class line_t {
public:
  line_t() : line_t(false, "") {}
  line_t(bool wrapped, std::string text);
  explicit line_t(std::string text) : line_t(false, std::move(text)) {}

  line_add_result_t add(int x, char c, ins_ovr_mode_t mode);
  line_add_result_t del(int x, ins_ovr_mode_t mode);
  line_add_result_t bs(int x, ins_ovr_mode_t mode);
  void push_back(char c);

  [[nodiscard]] bool wrapped() const noexcept { return wrapped_; }
  // Clearing the soft wrap also clears the hyphen-wrap mark.
  void wrapped(bool b) {
    wrapped_ = b;
    if (!b) {
      hyphen_wrapped_ = false;
    }
  }

  // True if this soft-wrapped line was broken right after an in-word hyphen
  // ("well-" / "known"), so it joins the next line with no space. Recorded
  // when the line is wrapped and saved as a marker before the trailing ^A,
  // so editing the characters at the break does not change how the lines
  // join.
  [[nodiscard]] bool hyphen_wrapped() const noexcept { return wrapped_ && hyphen_wrapped_; }
  void hyphen_wrapped(bool b) { hyphen_wrapped_ = b; }

  [[nodiscard]] std::size_t size() const;

  // Specialized stuff
  int last_space_before(int maxlen);
  void set_wwiv_color(int c);
  [[nodiscard]] int wwiv_color() const noexcept;

  void assign(const std::vector<cell_t>& cells);
  void append(const std::vector<cell_t>& cells);
  [[nodiscard]] const std::vector<cell_t>& cells() const { return cell_; }
  std::vector<cell_t> substr(int start, int end);
  std::vector<cell_t> substr(int start);
  // Gets a line of text that can be displayed using bputs
  [[nodiscard]] std::string to_colored_text(int default_last_color) const;

private:
  bool wrapped_{false};
  bool hyphen_wrapped_{false};
  std::vector<cell_t> cell_;
  int size_{0};
  int wwiv_color_{0};
};

}

#endif