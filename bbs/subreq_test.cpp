/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services              */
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
#include "bbs/subreq.h"

#include "gtest/gtest.h"
#include <string>

TEST(SubsLstTest, Line) {
  const auto e = parse_subs_lst_line("GENCHAT 1234 RT General Chat");
  ASSERT_TRUE(e);
  EXPECT_EQ("GENCHAT", e->stype);
  EXPECT_EQ(1234, e->host);
  EXPECT_EQ(OPTION_AUTO | OPTION_NO_TAG, e->options);
  EXPECT_EQ("General Chat", e->description);
}

TEST(SubsLstTest, Columns) {
  const auto e = parse_subs_lst_line("GENCHAT   1234  GNA   General  Chat");
  ASSERT_TRUE(e);
  EXPECT_EQ(1234, e->host);
  EXPECT_EQ(OPTION_GATED | OPTION_NETVAL | OPTION_ANSI, e->options);
  EXPECT_EQ("General  Chat", e->description);
}

// The options column is blank, so the T isn't an option.
TEST(SubsLstTest, NoOptions) {
  const auto e = parse_subs_lst_line("1\t2     The Sub");
  ASSERT_TRUE(e);
  EXPECT_EQ("1", e->stype);
  EXPECT_EQ(2, e->host);
  EXPECT_EQ(0, e->options);
  EXPECT_EQ("The Sub", e->description);
}

TEST(SubsLstTest, NoDescription) {
  const auto e = parse_subs_lst_line("GENCHAT 1234 R");
  ASSERT_TRUE(e);
  EXPECT_EQ(OPTION_AUTO, e->options);
  EXPECT_TRUE(e->description.empty());
}

TEST(SubsLstTest, NotASub) {
  EXPECT_FALSE(parse_subs_lst_line(""));
  EXPECT_FALSE(parse_subs_lst_line("  a comment"));
  EXPECT_FALSE(parse_subs_lst_line("GENCHAT"));
  EXPECT_FALSE(parse_subs_lst_line("GENCHAT   "));
  EXPECT_FALSE(parse_subs_lst_line("GENCHAT 1234"));
}

// This overflowed the 100 characters set aside for it.
TEST(SubsLstTest, LongDescription) {
  const std::string desc(500, 'x');
  const auto e = parse_subs_lst_line("GENCHAT 1234 R " + desc);
  ASSERT_TRUE(e);
  EXPECT_EQ(desc, e->description);
}
