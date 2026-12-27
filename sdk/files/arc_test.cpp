/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2020-2022, WWIV Software Services               */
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
#include "sdk/files/arc.h"

#include "core/strings.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <cstring>
#include <string>
#include <vector>

using namespace wwiv::sdk::files;

namespace {

arcrec make_arc(const char* ext, const char* name) {
  arcrec a{};
  wwiv::strings::to_char_array(a.extension, ext);
  wwiv::strings::to_char_array(a.name, name);
  return a;
}

std::vector<arcrec> default_arcs() {
  return {make_arc("ZIP", "PkZip"), make_arc("ARC", "PkPak"), make_arc("LZH", "LHA")};
}

} // namespace

TEST(FindArcrecByTypeTest, ExactMatch) {
  const auto arcs = default_arcs();
  const auto arc = find_arcrec_by_type(arcs, "ARC");
  ASSERT_TRUE(arc.has_value());
  EXPECT_STREQ("PkPak", arc->name);
}

TEST(FindArcrecByTypeTest, CaseInsensitiveMatch) {
  const auto arcs = default_arcs();
  const auto arc = find_arcrec_by_type(arcs, "arc");
  ASSERT_TRUE(arc.has_value());
  EXPECT_STREQ("PkPak", arc->name);

  const auto lower_record = std::vector<arcrec>{make_arc("lzh", "LHA")};
  const auto lzh = find_arcrec_by_type(lower_record, "LZH");
  ASSERT_TRUE(lzh.has_value());
  EXPECT_STREQ("LHA", lzh->name);
}

TEST(FindArcrecByTypeTest, NoMatchReturnsNullopt) {
  const auto arcs = default_arcs();
  EXPECT_FALSE(find_arcrec_by_type(arcs, "ZOO").has_value());
  EXPECT_FALSE(find_arcrec_by_type(arcs, "").has_value());
}

TEST(FindArcrecByTypeTest, LegacyRecordWithoutNulTerminator) {
  arcrec a{};
  std::memcpy(a.extension, "ZIPZ", sizeof(a.extension));
  wwiv::strings::to_char_array(a.name, "Four");
  const std::vector<arcrec> arcs{a};
  const auto arc = find_arcrec_by_type(arcs, "ZIPZ");
  ASSERT_TRUE(arc.has_value());
  EXPECT_STREQ("Four", arc->name);
}

TEST(FindArcrecByTypeTest, DefaultExactMatch) {
  const auto arcs = default_arcs();
  const auto arc = find_arcrec_by_type(arcs, "LZH", "ZIP");
  ASSERT_TRUE(arc.has_value());
  EXPECT_STREQ("LHA", arc->name);
}

TEST(FindArcrecByTypeTest, DefaultBlankFallsBackToZip) {
  const auto arcs = default_arcs();
  for (const auto* blank : {"", "   "}) {
    const auto arc = find_arcrec_by_type(arcs, blank, "ZIP");
    ASSERT_TRUE(arc.has_value()) << blank;
    EXPECT_STREQ("PkZip", arc->name);
  }
}

TEST(FindArcrecByTypeTest, DefaultUnknownFallsBackToZip) {
  const auto arcs = default_arcs();
  const auto arc = find_arcrec_by_type(arcs, "ZOO", "ZIP");
  ASSERT_TRUE(arc.has_value());
  EXPECT_STREQ("PkZip", arc->name);
}

TEST(FindArcrecByTypeTest, DefaultMissingZipReturnsNullopt) {
  const std::vector<arcrec> arcs{make_arc("ARC", "PkPak")};
  EXPECT_FALSE(find_arcrec_by_type(arcs, "ZOO", "ZIP").has_value());
  EXPECT_FALSE(find_arcrec_by_type(arcs, "", "ZIP").has_value());
}
