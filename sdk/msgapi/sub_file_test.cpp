/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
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
#include "sdk/msgapi/sub_file.h"

#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <filesystem>
#include <initializer_list>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::strings;

class SubFileTest : public testing::Test {
protected:
  void SetUp() override { path_ = helper.CreateTempFilePath("general.sub"); }

  static postrec Post(const std::string& title, uint32_t qscan) {
    postrec p{};
    to_char_array(p.title, title);
    p.qscan = qscan;
    p.daten = 915192000;
    p.owneruser = 1;
    return p;
  }

  // Makes a sub with a post for each qscan, which is its title too.
  void Create(std::initializer_list<uint32_t> qscans) {
    SubFile f(path_, SubFile::Access::create);
    ASSERT_TRUE(f.IsOpen());
    for (const auto q : qscans) {
      ASSERT_TRUE(f.add(Post(std::to_string(q), q)));
    }
  }

  // Uses f if the file is already open, since opening it again would wait for f to be closed.
  static std::string Titles(SubFile& f) {
    std::string s;
    for (auto i = 1; i <= f.number_of_posts(); i++) {
      s += StrCat(f.read(i).value_or(Post("NONE", 0)).title, " ");
    }
    return s;
  }
  std::string Titles() {
    SubFile f(path_, SubFile::Access::read);
    return Titles(f);
  }

  // Changes the header record without SubFile.
  void WriteRawHeader(const postrec& h) {
    DataFile<postrec> f(path_, File::modeBinary | File::modeReadWrite);
    ASSERT_TRUE(f && f.Write(0, &h));
  }

  wwiv::core::test::FileHelper helper;
  std::filesystem::path path_;
};

TEST_F(SubFileTest, Missing) {
  EXPECT_FALSE(SubFile(path_, SubFile::Access::read).IsOpen());
  SubFile f(path_, SubFile::Access::write);
  EXPECT_FALSE(f.IsOpen());
  EXPECT_EQ(0, f.number_of_posts());
  EXPECT_FALSE(f.read(1).has_value());
  EXPECT_FALSE(f.add(Post("1", 1)));
  EXPECT_FALSE(f.remove(1));
  auto n = 1;
  EXPECT_FALSE(f.find(n, Post("1", 1)));
  EXPECT_FALSE(std::filesystem::exists(path_));
}

TEST_F(SubFileTest, Create_WritesHeader) {
  Create({});
  EXPECT_EQ(sizeof(postrec), std::filesystem::file_size(path_));
  const auto h = SubFile(path_, SubFile::Access::read).header();
  ASSERT_TRUE(h.has_value());
  EXPECT_STREQ("WWIV\x1A", h->signature);
  EXPECT_EQ(0, h->active_message_count);
}

TEST_F(SubFileTest, Create_KeepsPosts) {
  Create({1, 2});
  Create({3});
  EXPECT_EQ("1 2 3 ", Titles());
}

TEST_F(SubFileTest, Read) {
  Create({1, 2});
  SubFile f(path_, SubFile::Access::read);
  EXPECT_STREQ("2", f.read(2)->title);
  // The header isn't a post.
  EXPECT_FALSE(f.read(0).has_value());
  EXPECT_FALSE(f.read(3).has_value());
}

TEST_F(SubFileTest, Write) {
  Create({1, 2});
  SubFile f(path_, SubFile::Access::write);
  EXPECT_TRUE(f.write(1, Post("new", 1)));
  EXPECT_FALSE(f.write(0, Post("header", 1)));
  EXPECT_EQ("new 2 ", Titles(f));
}

TEST_F(SubFileTest, Remove) {
  Create({1, 2, 3, 4});
  SubFile f(path_, SubFile::Access::write);
  EXPECT_TRUE(f.remove(2));
  EXPECT_EQ("1 3 4 ", Titles(f));
  EXPECT_TRUE(f.remove(3));
  EXPECT_EQ("1 3 ", Titles(f));
  EXPECT_FALSE(f.remove(3));
  EXPECT_FALSE(f.remove(0));
  // The record of a removed post is used again.
  EXPECT_TRUE(f.add(Post("5", 5)));
  EXPECT_EQ("1 3 5 ", Titles(f));
}

TEST_F(SubFileTest, ChangesAreCounted) {
  Create({1, 2});
  SubFile f(path_, SubFile::Access::write);
  const auto start = f.header()->mod_count;
  EXPECT_TRUE(f.add(Post("3", 3)));
  EXPECT_EQ(start + 1, f.header()->mod_count);
  EXPECT_TRUE(f.remove(1));
  EXPECT_EQ(start + 2, f.header()->mod_count);
}

// The header of a 4.x sub is a postrec with only the number of posts in owneruser.
TEST_F(SubFileTest, OldHeader) {
  Create({1, 2});
  postrec h{};
  h.owneruser = 2;
  to_char_array(h.title, "junk");
  WriteRawHeader(h);
  EXPECT_EQ("1 2 ", Titles());
  SubFile f(path_, SubFile::Access::write);
  EXPECT_TRUE(f.add(Post("3", 3)));
  EXPECT_EQ("1 2 3 ", Titles(f));
  EXPECT_STREQ("WWIV\x1A", f.header()->signature);
}

// A file that was cut off has fewer posts than its header says.
TEST_F(SubFileTest, HeaderCountsMissingPosts) {
  Create({1, 2, 3});
  std::filesystem::resize_file(path_, 3 * sizeof(postrec));
  EXPECT_EQ("1 2 ", Titles());
  EXPECT_TRUE(SubFile(path_, SubFile::Access::write).add(Post("4", 4)));
  EXPECT_EQ("1 2 4 ", Titles());
}

TEST_F(SubFileTest, Find) {
  Create({10, 20, 30, 40, 50});
  SubFile f(path_, SubFile::Access::read);
  struct {
    int from;
    uint32_t qscan;
    int num;
    bool found;
  } cases[] = {
      {3, 30, 3, true},  {5, 20, 2, true},  {2, 50, 5, true},  {9, 50, 5, true},
      {9, 10, 1, true},  {4, 25, 2, false}, {1, 25, 3, false}, {3, 5, 0, false},
      {2, 60, 5, false}, {3, 35, 4, false}, {0, 10, 0, false},
  };
  for (const auto& c : cases) {
    SCOPED_TRACE(StrCat(c.from, " ", c.qscan));
    auto n = c.from;
    EXPECT_EQ(c.found, f.find(n, Post(std::to_string(c.qscan), c.qscan)));
    EXPECT_EQ(c.num, n);
  }
}

// The size comes from the open file, since File::length() returns 0 if it can't look at the path.
TEST_F(SubFileTest, PathGone_KeepsCount) {
#ifdef _WIN32
  GTEST_SKIP() << "An open file can't be renamed on Windows.";
#endif
  Create({1, 2});
  SubFile f(path_, SubFile::Access::write);
  const auto new_path = helper.CreateTempFilePath("renamed.sub");
  std::filesystem::rename(path_, new_path);
  EXPECT_EQ(2, f.number_of_posts());
  EXPECT_TRUE(f.add(Post("3", 3)));
  EXPECT_EQ("1 2 3 ", Titles(f));
}
