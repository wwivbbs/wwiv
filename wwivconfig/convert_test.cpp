/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */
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
#include "core/test/wwivtest.h"
#include "gtest/gtest.h"

#include "core/file.h"
#include "core/test/file_helper.h"
#include "wwivconfig/convert.h"

#include <algorithm>
#include <filesystem>
#include <string>

using namespace wwiv::core;
using namespace wwiv::core::test;
using namespace wwiv::wwivconfig::convert;

class ConvertDisplayFilesTest : public ::testing::Test {
protected:
  std::filesystem::path Create(const std::string& name, const std::string& contents = "x") {
    return helper.CreateTempFile(name, contents);
  }
  [[nodiscard]] bool Exists(const std::string& name) const {
    return File::Exists(FilePath(helper.TempDir(), name));
  }

  FileHelper helper;
};

TEST_F(ConvertDisplayFilesTest, RenamesWidthFiles) {
  Create("logon.132.ans");
  Create("fs_msgread.120.msg");
  Create("menu.80.b&w");
  Create("welcome.001.ans");

  const auto results = rename_width_display_files(helper.TempDir());
  ASSERT_EQ(4u, results.size());
  for (const auto& r : results) {
    EXPECT_EQ(display_file_rename_result_t::renamed, r.result) << r.from;
  }
  EXPECT_TRUE(Exists("logon.c132.ans"));
  EXPECT_TRUE(Exists("fs_msgread.c120.msg"));
  EXPECT_TRUE(Exists("menu.c80.b&w"));
  EXPECT_TRUE(Exists("welcome.c1.ans"));
  EXPECT_FALSE(Exists("logon.132.ans"));
  EXPECT_FALSE(Exists("fs_msgread.120.msg"));
  EXPECT_FALSE(Exists("menu.80.b&w"));
  EXPECT_FALSE(Exists("welcome.001.ans"));
}

TEST_F(ConvertDisplayFilesTest, LeavesOtherFilesAlone) {
  Create("logon.ans");
  Create("logon.c132.ans");
  Create("logon.1.c132.ans");
  Create("welcome.0");
  Create("welcome.1");
  Create("notes.80.txt");
  Create("a.b.80.ans");

  EXPECT_TRUE(rename_width_display_files(helper.TempDir()).empty());
  EXPECT_TRUE(Exists("logon.ans"));
  EXPECT_TRUE(Exists("logon.c132.ans"));
  EXPECT_TRUE(Exists("logon.1.c132.ans"));
  EXPECT_TRUE(Exists("welcome.0"));
  EXPECT_TRUE(Exists("welcome.1"));
  EXPECT_TRUE(Exists("notes.80.txt"));
  EXPECT_TRUE(Exists("a.b.80.ans"));
}

TEST_F(ConvertDisplayFilesTest, Conflict) {
  Create("logon.132.ans", "old");
  Create("logon.c132.ans", "new");

  const auto results = rename_width_display_files(helper.TempDir());
  ASSERT_EQ(1u, results.size());
  EXPECT_EQ(display_file_rename_result_t::exists, results.front().result);
  EXPECT_EQ("old", helper.ReadFile(FilePath(helper.TempDir(), "logon.132.ans")));
  EXPECT_EQ("new", helper.ReadFile(FilePath(helper.TempDir(), "logon.c132.ans")));
}

TEST_F(ConvertDisplayFilesTest, MissingDir) {
  EXPECT_TRUE(rename_width_display_files(FilePath(helper.TempDir(), "nope")).empty());
}

TEST_F(ConvertDisplayFilesTest, Dirs_GFilesAndEachMenuSet) {
  ASSERT_TRUE(helper.Mkdir("gfiles"));
  ASSERT_TRUE(helper.Mkdir("menus"));
  ASSERT_TRUE(helper.Mkdir("menus/wwiv"));
  ASSERT_TRUE(helper.Mkdir("menus/wwiv/gfiles"));
  ASSERT_TRUE(helper.Mkdir("menus/lite"));
  Create("menus/readme.txt");

  const auto gfiles = FilePath(helper.TempDir(), "gfiles");
  const auto menus = FilePath(helper.TempDir(), "menus");
  auto dirs = display_file_dirs(gfiles, menus);
  ASSERT_FALSE(dirs.empty());
  EXPECT_EQ(gfiles, dirs.front());
  std::ranges::sort(dirs);
  std::vector<std::filesystem::path> expected{
      gfiles,
      FilePath(menus, "lite"),
      FilePath(FilePath(menus, "lite"), "gfiles"),
      FilePath(menus, "wwiv"),
      FilePath(FilePath(menus, "wwiv"), "gfiles"),
  };
  std::ranges::sort(expected);
  EXPECT_EQ(expected, dirs);
}

TEST_F(ConvertDisplayFilesTest, Dirs_NoMenuDir) {
  const auto gfiles = FilePath(helper.TempDir(), "gfiles");
  const std::vector<std::filesystem::path> expected{gfiles};
  EXPECT_EQ(expected, display_file_dirs(gfiles, FilePath(helper.TempDir(), "nope")));
}

TEST_F(ConvertDisplayFilesTest, RenamesInMenuSetGFiles) {
  ASSERT_TRUE(helper.Mkdir("menus"));
  ASSERT_TRUE(helper.Mkdir("menus/wwiv"));
  ASSERT_TRUE(helper.Mkdir("menus/wwiv/gfiles"));
  Create("menus/wwiv/main.132.ans");
  Create("menus/wwiv/gfiles/logoff.160.msg");

  for (const auto& dir : display_file_dirs(FilePath(helper.TempDir(), "gfiles"),
                                           FilePath(helper.TempDir(), "menus"))) {
    rename_width_display_files(dir);
  }
  EXPECT_TRUE(Exists("menus/wwiv/main.c132.ans"));
  EXPECT_TRUE(Exists("menus/wwiv/gfiles/logoff.c160.msg"));
  EXPECT_FALSE(Exists("menus/wwiv/main.132.ans"));
  EXPECT_FALSE(Exists("menus/wwiv/gfiles/logoff.160.msg"));
}
