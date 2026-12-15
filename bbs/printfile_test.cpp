/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2014-2022, WWIV Software Services               */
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
#include "gtest/gtest.h"

#include "bbs/bbs_helper.h"
#include "common/output.h"
#include "common/printfile.h"
#include "core/file.h"
#include "core/strings.h"
#include <set>
#include <string>

using wwiv::sdk::User;
using namespace wwiv::common;
using namespace wwiv::sdk;
using namespace wwiv::core;
using namespace wwiv::strings;

class PrintFileTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    helper.user()->screen_width(80);
    helper.user()->screen_lines(25);
    helper.config().config_revision_number(kConfigRevisionDisplayFileVariants);
    const auto lang = FilePath(helper.files().TempDir(), "en/gfiles");
    const auto gfiles = FilePath(helper.files().TempDir(), "gfiles");
    dirs.push_back(lang);
    dirs.push_back(gfiles);
  }

  std::filesystem::path CreateTempFile(const std::string& name) {
    return helper.files().CreateTempFile(name, "1");
  }

  std::filesystem::path CreateFullPathToPrint(const std::string& basename) const {
    return wwiv::common::CreateFullPathToPrint(dirs, *helper.user(), helper.config(), basename);
  }

  // Resolves basename for an ANSI color user of the given size, with the random source
  // always returning pick (clamped to the pool).
  std::filesystem::path Resolve(const std::string& basename, int cols, int lines, int pick = 0,
                                bool legacy = false) const {
    display_file_request_t r{};
    r.ansi = true;
    r.color = true;
    r.cols = cols;
    r.lines = lines;
    r.bare_number_is_width = legacy;
    return ResolveDisplayFile(dirs, basename, r, [pick](int) { return pick; });
  }

  // Every file that basename can resolve to for the given size, across all random picks.
  // Picks past the end of the pool are clamped, so this covers pools of up to 16 files.
  std::set<std::filesystem::path> Pool(const std::string& basename, int cols, int lines) const {
    std::set<std::filesystem::path> pool;
    for (int i = 0; i < 16; i++) {
      pool.insert(Resolve(basename, cols, lines, i));
    }
    return pool;
  }

  BbsHelper helper{};
  std::vector<std::filesystem::path> dirs;
};

TEST_F(PrintFileTest, LanguageDir) {
  const auto expected_ans = CreateTempFile("en/gfiles/one.ans");
  const auto expected_bw = CreateTempFile("en/gfiles/one.b&w");
  const auto expected_msg = CreateTempFile("en/gfiles/one.msg");
  CreateTempFile("gfiles/one.ans");
  CreateTempFile("gfiles/one.b&w");
  CreateTempFile("gfiles/one.msg");

  helper.user()->SetStatus(0);
  const auto actual_msg = CreateFullPathToPrint("one");
  EXPECT_EQ(expected_msg, actual_msg);

  helper.user()->set_flag(User::flag_ansi);
  const auto actual_bw = CreateFullPathToPrint("one");
  EXPECT_EQ(expected_bw, actual_bw);

  helper.user()->set_flag(User::status_color);
  const auto actual_ans = CreateFullPathToPrint("one");
  EXPECT_EQ(expected_ans, actual_ans);
}

TEST_F(PrintFileTest, GFilesOnly_NoExt) {
  const auto expected_ans = CreateTempFile("gfiles/one.ans");
  const auto expected_bw = CreateTempFile("gfiles/one.b&w");
  const auto expected_msg = CreateTempFile("gfiles/one.msg");

  helper.user()->SetStatus(0);
  const auto actual_msg = CreateFullPathToPrint("one");
  EXPECT_EQ(expected_msg, actual_msg);

  helper.user()->set_flag(User::flag_ansi);
  const auto actual_bw = CreateFullPathToPrint("one");
  EXPECT_EQ(expected_bw, actual_bw);

  helper.user()->set_flag(User::status_color);
  const auto actual_ans = CreateFullPathToPrint("one");
  EXPECT_EQ(expected_ans, actual_ans);
}

TEST_F(PrintFileTest, WithExtension) {
  const auto expected_ans = CreateTempFile("gfiles/one.ans");
  const auto expected_bw = CreateTempFile("gfiles/one.b&w");
  const auto expected_msg = CreateTempFile("gfiles/one.msg");
  CreateTempFile("gfiles/one.1.ans");
  CreateTempFile("gfiles/one.c132.ans");

  const auto actual_msg = CreateFullPathToPrint("one.msg");
  EXPECT_EQ(expected_msg, actual_msg);
  const auto actual_bw = CreateFullPathToPrint("one.b&w");
  EXPECT_EQ(expected_bw, actual_bw);
  const auto actual_ans = CreateFullPathToPrint("one.ans");
  EXPECT_EQ(expected_ans, actual_ans);
}

TEST_F(PrintFileTest, FullyQualified) {
  const auto expected = CreateTempFile("gfiles/one.ans");
  const auto actual = CreateFullPathToPrint(expected.string());
  EXPECT_EQ(expected, actual);
}

TEST_F(PrintFileTest, NotFound) {
  CreateTempFile("gfiles/two.ans");
  CreateTempFile("gfiles/one.txt");
  CreateTempFile("gfiles/one");
  CreateTempFile("gfiles/oneself.ans");
  EXPECT_EQ(std::filesystem::path("one"), CreateFullPathToPrint("one"));
}

TEST_F(PrintFileTest, Type_OnlyVersionedFiles) {
  // No plain one.ans; the type is present because one.1.ans exists.
  const auto ans1 = CreateTempFile("gfiles/one.1.ans");
  CreateTempFile("gfiles/one.msg");
  EXPECT_EQ(ans1, Resolve("one", 80, 25));
}

TEST_F(PrintFileTest, Type_NonAnsiUserFallsToNextDir) {
  CreateTempFile("en/gfiles/one.ans");
  const auto msg = CreateTempFile("gfiles/one.msg");
  helper.user()->SetStatus(0);
  EXPECT_EQ(msg, CreateFullPathToPrint("one"));
}

TEST_F(PrintFileTest, Size_PicksWidestThatFits) {
  CreateTempFile("gfiles/one.msg");
  const auto c80 = CreateTempFile("gfiles/one.c80.msg");
  CreateTempFile("gfiles/one.c120.msg");
  const auto c132 = CreateTempFile("gfiles/one.c132.msg");
  CreateTempFile("gfiles/one.c40.msg");

  helper.user()->SetStatus(0);
  EXPECT_EQ(c80, CreateFullPathToPrint("one"));
  helper.user()->screen_width(140);
  EXPECT_EQ(c132, CreateFullPathToPrint("one"));
}

TEST_F(PrintFileTest, Size_NoneFitUsesUnsized) {
  const auto msg = CreateTempFile("gfiles/one.msg");
  CreateTempFile("gfiles/one.c100.msg");
  CreateTempFile("gfiles/one.c132.msg");
  helper.user()->SetStatus(0);
  EXPECT_EQ(msg, CreateFullPathToPrint("one"));
}

TEST_F(PrintFileTest, Size_NoFitUsesSmallest) {
  const auto c100 = CreateTempFile("gfiles/one.c100.ans");
  CreateTempFile("gfiles/one.c132.ans");
  CreateTempFile("gfiles/one.c100x50.ans");
  EXPECT_EQ(c100, Resolve("one", 80, 25));
}

TEST_F(PrintFileTest, Size_Lines) {
  const auto plain = CreateTempFile("gfiles/one.ans");
  const auto c132 = CreateTempFile("gfiles/one.c132.ans");
  const auto c132x50 = CreateTempFile("gfiles/one.c132x50.ans");
  const auto c160x50 = CreateTempFile("gfiles/one.c160x50.ans");

  EXPECT_EQ(plain, Resolve("one", 80, 60));
  EXPECT_EQ(c132, Resolve("one", 132, 25));
  EXPECT_EQ(c132x50, Resolve("one", 132, 50));
  EXPECT_EQ(c132x50, Resolve("one", 159, 60));
  EXPECT_EQ(c160x50, Resolve("one", 200, 60));
  EXPECT_EQ(c132, Resolve("one", 200, 49));
}

TEST_F(PrintFileTest, Random_PoolIncludesPlainFile) {
  const auto plain = CreateTempFile("gfiles/logoff.ans");
  const auto v1 = CreateTempFile("gfiles/logoff.1.ans");
  const auto v2 = CreateTempFile("gfiles/logoff.2.ans");
  CreateTempFile("gfiles/logoff.c132.ans");

  const std::set<std::filesystem::path> expected{plain, v1, v2};
  EXPECT_EQ(expected, Pool("logoff", 80, 25));
  EXPECT_EQ(plain, Resolve("logoff", 80, 25, 0));
  EXPECT_EQ(v1, Resolve("logoff", 80, 25, 1));
  EXPECT_EQ(v2, Resolve("logoff", 80, 25, 2));
}

TEST_F(PrintFileTest, Random_Gaps) {
  const auto v3 = CreateTempFile("gfiles/one.3.ans");
  const auto v10 = CreateTempFile("gfiles/one.10.ans");
  const auto v7 = CreateTempFile("gfiles/one.7.ans");

  const std::set<std::filesystem::path> expected{v3, v7, v10};
  EXPECT_EQ(expected, Pool("one", 80, 25));
  EXPECT_EQ(v3, Resolve("one", 80, 25, 0));
  EXPECT_EQ(v7, Resolve("one", 80, 25, 1));
  EXPECT_EQ(v10, Resolve("one", 80, 25, 2));
}

TEST_F(PrintFileTest, Random_OutOfRangeIsClamped) {
  CreateTempFile("gfiles/one.1.ans");
  const auto v2 = CreateTempFile("gfiles/one.2.ans");
  EXPECT_EQ(v2, Resolve("one", 80, 25, 99));
}

TEST_F(PrintFileTest, Mixed_SizeThenRandom) {
  // From the proposal:
  //   logoff.ans          logoff.1.ans          logoff.2.ans
  //   logoff.c132.ans     logoff.1.c132.ans
  //   logoff.c160x50.ans
  const auto plain = CreateTempFile("gfiles/logoff.ans");
  const auto v1 = CreateTempFile("gfiles/logoff.1.ans");
  const auto v2 = CreateTempFile("gfiles/logoff.2.ans");
  const auto c132 = CreateTempFile("gfiles/logoff.c132.ans");
  const auto v1c132 = CreateTempFile("gfiles/logoff.1.c132.ans");
  const auto c160x50 = CreateTempFile("gfiles/logoff.c160x50.ans");

  EXPECT_EQ((std::set<std::filesystem::path>{plain, v1, v2}), Pool("logoff", 80, 25));
  EXPECT_EQ((std::set<std::filesystem::path>{c132, v1c132}), Pool("logoff", 132, 25));
  EXPECT_EQ((std::set<std::filesystem::path>{c132, v1c132}), Pool("logoff", 160, 49));
  EXPECT_EQ((std::set<std::filesystem::path>{c160x50}), Pool("logoff", 160, 50));
}

TEST_F(PrintFileTest, Mixed_FirstDirWithMatchWins) {
  const auto lang1 = CreateTempFile("en/gfiles/one.1.ans");
  CreateTempFile("gfiles/one.ans");
  CreateTempFile("gfiles/one.2.ans");
  EXPECT_EQ((std::set<std::filesystem::path>{lang1}), Pool("one", 80, 25));
}

TEST_F(PrintFileTest, Legacy_BareNumberIsWidth) {
  const auto plain = CreateTempFile("gfiles/one.ans");
  const auto w120 = CreateTempFile("gfiles/one.120.ans");
  const auto w001 = CreateTempFile("gfiles/one.001.ans");

  // Before config revision 7, one.001.ans means "1 column or wider".
  EXPECT_EQ(w001, Resolve("one", 80, 25, 0, true));
  EXPECT_EQ(w120, Resolve("one", 132, 25, 0, true));
  // After, they're random versions.
  EXPECT_EQ(plain, Resolve("one", 80, 25, 0, false));
  EXPECT_EQ(w001, Resolve("one", 80, 25, 1, false));
  EXPECT_EQ(w120, Resolve("one", 80, 25, 2, false));
}

TEST_F(PrintFileTest, Legacy_BareWidthNeedsPlainFile) {
  CreateTempFile("gfiles/one.132.ans");
  const auto msg = CreateTempFile("gfiles/one.msg");
  const auto c80 = CreateTempFile("gfiles/two.c80.ans");

  // Before revision 7, one.132.ans was never used without one.ans.
  EXPECT_EQ(msg, Resolve("one", 80, 25, 0, true));
  EXPECT_EQ(msg, Resolve("one", 132, 25, 0, true));
  // New-style names don't need the plain file.
  EXPECT_EQ(c80, Resolve("two", 80, 25, 0, true));
}

TEST_F(PrintFileTest, Legacy_FromConfigRevision) {
  CreateTempFile("gfiles/one.msg");
  const auto w001 = CreateTempFile("gfiles/one.001.msg");
  const auto c120 = CreateTempFile("gfiles/one.c120.msg");
  helper.user()->SetStatus(0);
  helper.config().config_revision_number(kConfigRevisionDisplayFileVariants - 1);
  // one.001.msg is a width, and new-style names still work.
  EXPECT_EQ(w001, CreateFullPathToPrint("one"));
  helper.user()->screen_width(132);
  EXPECT_EQ(c120, CreateFullPathToPrint("one"));
}

TEST(DisplayFileNameTest, Parse) {
  auto n = ParseDisplayFileName("welcome", "welcome.ans", false);
  ASSERT_TRUE(n);
  EXPECT_EQ(0, n->version);
  EXPECT_EQ(0, n->cols);
  EXPECT_EQ(0, n->lines);
  EXPECT_EQ("ans", n->ext);

  n = ParseDisplayFileName("welcome", "welcome.2.c160x50.b&w", false);
  ASSERT_TRUE(n);
  EXPECT_EQ(2, n->version);
  EXPECT_EQ(160, n->cols);
  EXPECT_EQ(50, n->lines);
  EXPECT_EQ("b&w", n->ext);

  n = ParseDisplayFileName("welcome", "welcome.c132.msg", false);
  ASSERT_TRUE(n);
  EXPECT_EQ(0, n->version);
  EXPECT_EQ(132, n->cols);
  EXPECT_EQ(0, n->lines);

  n = ParseDisplayFileName("welcome", "welcome.132.msg", true);
  ASSERT_TRUE(n);
  EXPECT_EQ(0, n->version);
  EXPECT_EQ(132, n->cols);
}

TEST(DisplayFileNameTest, Parse_NotDisplayFiles) {
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.0", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.txt", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome2.ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome..ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.c.ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.c80x.ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.x.ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.c80.1.ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.1.2.ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.1.c80.c90.ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "welcome.99999999999.ans", false));
  EXPECT_FALSE(ParseDisplayFileName("welcome", "other.ans", false));
}
