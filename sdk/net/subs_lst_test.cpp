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

#include "sdk/net/subs_lst.h"

#include "gtest/gtest.h"
#include "sdk/sdk_helper.h"

#include <filesystem>
#include <fstream>
#include <string>

using namespace wwiv::sdk::net;

namespace {

void write_text(const std::filesystem::path& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary);
  f << text;
}

} // namespace

TEST(SdkSubsLstTest, ParsesLinesAndFlags) {
  const auto e = parse_subs_lst_line("GENCHAT   1234  AGRNT General  Chat");
  ASSERT_TRUE(e);
  EXPECT_EQ("GENCHAT", e->stype);
  EXPECT_EQ(1234, e->host);
  EXPECT_EQ(OPTION_AUTO | OPTION_NO_TAG | OPTION_GATED | OPTION_NETVAL | OPTION_ANSI, e->options);
  EXPECT_EQ("General  Chat", e->description);
  EXPECT_EQ("AGNRT", subs_lst_flags(e->options));

  const auto plain = parse_subs_lst_line("1\t2     The Sub");
  ASSERT_TRUE(plain);
  EXPECT_EQ(0, plain->options);
  EXPECT_EQ("The Sub", plain->description);

  EXPECT_FALSE(parse_subs_lst_line(""));
  EXPECT_FALSE(parse_subs_lst_line(" 11.  Hobbies"));
  EXPECT_FALSE(parse_subs_lst_line("GENCHAT 1234"));
}

TEST(SdkSubsLstTest, ParsesCategoryHeadings) {
  const auto c = parse_subs_category_line(" 11.  Hobbies/Crafts \r");
  ASSERT_TRUE(c);
  EXPECT_EQ(11, c->first);
  EXPECT_EQ("Hobbies/Crafts", c->second);
  EXPECT_FALSE(parse_subs_category_line(""));
  EXPECT_FALSE(parse_subs_category_line("  -------"));
  EXPECT_FALSE(parse_subs_category_line(" 1.5 something"));
  EXPECT_FALSE(parse_subs_category_line(" 99999. Too big"));
  EXPECT_FALSE(parse_subs_category_line(" 3. "));
}

TEST(SdkSubsLstTest, LoadsCategoriesAndContinuationFiles) {
  SdkHelper helper;
  const auto dir = helper.CreatePath("network");
  write_text(dir / "categ.net", "1. Computers\r\n11. Hobbies\r\n");
  write_text(dir / "subs.lst",
             " WWIVnet sub list\r\n"
             "FIRST   1 R First sub\r\n"
             "\r\n"
             " 1.  Computers\r\n"
             "COMP    2 GR Computers and such\r\n"
             " 11. Hobbies\r\n");
  write_text(dir / "subs.1",
             "HOBBY   3 GRT Hobbies\n"
             " 99. Miscellaneous\n"
             "MISC    4 N Other things\n"
             " Uncategorized Subs\n"
             "NONE    5     No category\n");
  // Loading stops at the first missing file, as //BE does.
  write_text(dir / "subs.3", "IGNORED 6 R Ignored\n");

  const auto list = load_subs_lst(dir);
  ASSERT_TRUE(list.found);
  ASSERT_EQ(5u, list.entries.size());
  EXPECT_EQ("FIRST", list.entries[0].stype);
  EXPECT_EQ(0, list.entries[0].category);
  EXPECT_EQ("First sub", list.entries[0].description);
  EXPECT_EQ(1, list.entries[1].category);
  EXPECT_EQ("HOBBY", list.entries[2].stype);
  EXPECT_EQ(11, list.entries[2].category);
  EXPECT_EQ(99, list.entries[3].category);
  EXPECT_EQ(0, list.entries[4].category);
  EXPECT_EQ("Computers", list.categories.at(1));
  EXPECT_EQ("Miscellaneous", list.categories.at(99));
}

TEST(SdkSubsLstTest, MissingFile) {
  SdkHelper helper;
  const auto list = load_subs_lst(helper.CreatePath("network"));
  EXPECT_FALSE(list.found);
  EXPECT_TRUE(list.entries.empty());
  EXPECT_TRUE(list.categories.empty());
}
