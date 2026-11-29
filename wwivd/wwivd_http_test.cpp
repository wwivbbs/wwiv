/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2026, WWIV Software Services             */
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
#include "wwivd/wwivd_http.h"

#include "core/test/file_helper.h"
#include "fmt/printf.h"
#include "gtest/gtest.h"
#include <string>

using namespace wwiv::wwivd;

namespace {

// The two line formats bbs/lilo.cpp writes.
std::string with_city(long caller, const std::string& name) {
  return fmt::sprintf("|#1%-6ld %-25.25s %-5.5s %-5.5s %-15.15s %-2.2s %-3.3s %-8.8s %2d", caller,
                      name, "17:04", "11/28", "Seattle", "WA", "USA", "Telnet", 2);
}

std::string with_city(long caller, const std::string& name, const std::string& city,
                      const std::string& state, const std::string& country, int ontoday) {
  return fmt::sprintf("|#1%-6ld %-25.25s %-5.5s %-5.5s %-15.15s %-2.2s %-3.3s %-8.8s %2d", caller,
                      name, "17:04", "11/28", city, state, country, "Telnet", ontoday);
}

std::string without_city(long caller, const std::string& name) {
  return fmt::sprintf("|#1%-6ld %-25.25s %-10.10s %-5.5s %-5.5s %-20.20s %2d", caller, name,
                      "English", "17:04", "11/28", "Telnet", 3);
}

} // namespace

TEST(ParseLastOnLineTest, WithCity) {
  const auto e = ParseLastOnLine(with_city(1234, "Rushfan #1"));
  ASSERT_TRUE(e);
  EXPECT_EQ(1234, e->caller_num);
  EXPECT_EQ("Rushfan #1", e->username);
  EXPECT_EQ("17:04", e->time);
  EXPECT_EQ("11/28", e->date);
  EXPECT_EQ("Seattle", e->city);
  EXPECT_EQ("WA", e->state);
  EXPECT_EQ("USA", e->country);
  EXPECT_EQ("Telnet", e->speed);
  EXPECT_EQ(2, e->ontoday);
}

TEST(ParseLastOnLineTest, WithoutCity) {
  const auto e = ParseLastOnLine(without_city(1234, "Rushfan #1"));
  ASSERT_TRUE(e);
  EXPECT_EQ("Rushfan #1", e->username);
  EXPECT_EQ("English", e->language);
  EXPECT_EQ("17:04", e->time);
  EXPECT_EQ("11/28", e->date);
  EXPECT_EQ("Telnet", e->speed);
  EXPECT_EQ(3, e->ontoday);
  EXPECT_TRUE(e->city.empty());
}

// %-6ld is a minimum width: a 7-digit caller number shifts every field.
TEST(ParseLastOnLineTest, SevenDigitCallerNumber) {
  for (const auto& line : {with_city(1234567, "Rushfan #1"), without_city(1234567, "Rushfan #1")}) {
    const auto e = ParseLastOnLine(line);
    ASSERT_TRUE(e) << line;
    EXPECT_EQ(1234567, e->caller_num);
    EXPECT_EQ("Rushfan #1", e->username);
    EXPECT_EQ("17:04", e->time);
  }
}

// A blank column is still its full width: it isn't a separator.
TEST(ParseLastOnLineTest, BlankCityStateCountry) {
  const auto e = ParseLastOnLine(with_city(1234, "Rushfan #1", "", "", "", 2));
  ASSERT_TRUE(e);
  EXPECT_EQ("Rushfan #1", e->username);
  EXPECT_EQ("17:04", e->time);
  EXPECT_TRUE(e->city.empty());
  EXPECT_TRUE(e->state.empty());
  EXPECT_TRUE(e->country.empty());
  EXPECT_EQ("Telnet", e->speed);
  EXPECT_EQ(2, e->ontoday);
}

TEST(ParseLastOnLineTest, BlankStateOnly) {
  const auto e = ParseLastOnLine(with_city(1234, "Rushfan #1", "London", "", "GBR", 1));
  ASSERT_TRUE(e);
  EXPECT_EQ("London", e->city);
  EXPECT_TRUE(e->state.empty());
  EXPECT_EQ("GBR", e->country);
  EXPECT_EQ(1, e->ontoday);
}

// %2d is a minimum width too.
TEST(ParseLastOnLineTest, ThreeDigitOnToday) {
  const auto e = ParseLastOnLine(with_city(1234, "Rushfan #1", "Seattle", "WA", "USA", 123));
  ASSERT_TRUE(e);
  EXPECT_EQ(123, e->ontoday);
}

TEST(ParseLastOnLineTest, Garbage) {
  EXPECT_FALSE(ParseLastOnLine(""));
  EXPECT_FALSE(ParseLastOnLine("|#1"));
  EXPECT_FALSE(ParseLastOnLine("not a laston line"));
  EXPECT_FALSE(ParseLastOnLine("123"));
}

TEST(LastCallerTest, NewestLine) {
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile(
      "laston.txt", with_city(1, "First #2") + "\r\n" + without_city(2, "Second #3") + "\r\n\r\n");
  const auto e = LastCaller(fn);
  ASSERT_TRUE(e);
  EXPECT_EQ("Second #3", e->username);
}

// A bad newest line doesn't fall back to an older caller.
TEST(LastCallerTest, BadNewestLine) {
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("laston.txt", with_city(1, "First #2") + "\r\ngarbage\r\n");
  EXPECT_FALSE(LastCaller(fn));
  EXPECT_EQ(1u, ParseLastOnFile(fn).size());
}

TEST(LastCallerTest, MissingFile) {
  wwiv::core::test::FileHelper helper;
  EXPECT_FALSE(LastCaller(helper.TempDir() / "laston.txt"));
}
