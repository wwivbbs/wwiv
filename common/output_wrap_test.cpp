/**************************************************************************/
/*                                                                        */
/*                            WWIV Version 5.x                            */
/*          Copyright (C)2020-2022, WWIV Software Services                */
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

#include "gtest/gtest.h"
#include "common/output.h"
#include <string>
#include <vector>

using namespace wwiv::common;

using lines_t = std::vector<std::string>;

static const std::string kRules =
    "8 to 64 characters, including an uppercase letter, a lowercase letter, and a digit";

TEST(OutputWrapTest, Label_FitsOnOneLine) {
  EXPECT_EQ(lines_t({"|#9Rules: |#2abc def"}), wrap_with_label("|#9Rules: |#2", "abc def", 80));
}

TEST(OutputWrapTest, Label_ContinuationRepeatsColorsAndIndents) {
  const auto lines = wrap_with_label("|#9Rules: |#2", kRules, 80);
  // The indent is 7 spaces, the visible width of "Rules: ".
  EXPECT_EQ(lines_t({"|#9Rules: |#28 to 64 characters, including an uppercase letter, a lowercase "
                     "letter,",
                     "|#9|#2       and a digit"}),
            lines);
}

TEST(OutputWrapTest, Label_NoIndentWhenLabelIsOnlyColor) {
  const auto lines = wrap_with_label("|#3", "aaa bbb ccc", 80);
  EXPECT_EQ(lines_t({"|#3aaa bbb ccc"}), lines);
  EXPECT_EQ(lines_t({"|#3aaa bbb ccc ddd eee fff ggg hhh", "|#3iii"}),
            wrap_with_label("|#3", "aaa bbb ccc ddd eee fff ggg hhh iii", 35));
}

TEST(OutputWrapTest, Label_AllColorCodesAreRepeated) {
  const auto lines =
      wrap_with_label("|17|15ab: |09", "aaaaaaaaaaaa bbbbbbbbbbbb cccccccccccc", 25);
  EXPECT_EQ(lines_t({"|17|15ab: |09aaaaaaaaaaaa", "|17|15|09    bbbbbbbbbbbb",
                     "|17|15|09    cccccccccccc"}),
            lines);
}

TEST(OutputWrapTest, Label_WithoutColorsAndLongLines) {
  const auto lines = wrap_with_label("ab: ", kRules, 80);
  ASSERT_EQ(2u, lines.size());
  for (const auto& l : lines) {
    EXPECT_LE(l.size(), 79u);
  }
  EXPECT_EQ("    a digit", lines.at(1));
}

TEST(OutputWrapTest, Label_EmptyTextPrintsLabel) {
  EXPECT_EQ(lines_t({"|#9Rules: |#2"}), wrap_with_label("|#9Rules: |#2", "", 80));
  EXPECT_EQ(lines_t({"|#9Rules: |#2"}), wrap_with_label("|#9Rules: |#2", "  ", 80));
}

TEST(OutputWrapTest, Label_NonPositiveWidthIs80) {
  EXPECT_EQ(wrap_with_label("|#9Rules: |#2", kRules, 80),
            wrap_with_label("|#9Rules: |#2", kRules, 0));
}

TEST(OutputWrapTest, Label_NarrowScreenKeeps20Columns) {
  const auto lines = wrap_with_label("|#9Rules: |#2", kRules, 20);
  ASSERT_GE(lines.size(), 3u);
  EXPECT_EQ("|#9Rules: |#28 to 64 characters,", lines.at(0));
  EXPECT_EQ("|#9|#2       including an", lines.at(1));
}

TEST(OutputWrapTest, Label_OnlyValidPipeCodesRepeat) {
  // "|##" and "|1#" are not color codes, and high-bit (CP437) characters
  // must not be passed to isdigit as negative values.
  const auto lines = wrap_with_label("|##|1#\xB3|#2: ", kRules, 40);
  ASSERT_GE(lines.size(), 2u);
  EXPECT_EQ(0u, lines.at(1).find("|#2 "));
}
