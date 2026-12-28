/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2014-2022, WWIV Software Services           */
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
#include "core/file.h"
#include "core/findfiles.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "core/wfndfile.h"
#include "gtest/gtest.h"

#include <map>
#include <string>
#include <thread>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::strings;

TEST(FindFiles, Suffix) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("msg00000.001", "");
  FindFiles ff(FilePath(helper.TempDir(), "msg*"), FindFiles::FindFilesType::any);
  auto f = ff.begin();
  EXPECT_EQ("msg00000.001", f->name);
  ++f;
  EXPECT_EQ(f, ff.end());
}

TEST(FindFiles, Prefix) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("msg00000.001", "");
  FindFiles ff(FilePath(helper.TempDir(), "*001"), FindFiles::FindFilesType::files);
  auto f = ff.begin();
  EXPECT_EQ("msg00000.001", f->name);
  ++f;
  EXPECT_EQ(f, ff.end());
}

TEST(FindFiles, SingleCharSuffix) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("msg00000.001", "");
  FindFiles ff(FilePath(helper.TempDir(), "msg00000.00?"), FindFiles::FindFilesType::files);
  auto f = ff.begin();
  EXPECT_EQ("msg00000.001", f->name);
  ++f;
  EXPECT_EQ(f, ff.end());
}

TEST(FindFiles, SingleCharPrefix) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("msg00000.001", "");
  FindFiles ff(FilePath(helper.TempDir(), "?sg00000.001"), FindFiles::FindFilesType::files);
  auto f = ff.begin();
  EXPECT_EQ("msg00000.001", f->name);
  ++f;
  EXPECT_EQ(f, ff.end());
}

TEST(FindFiles, SingleCharExtensionPrefix) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("msg00000.001", "");
  FindFiles ff(FilePath(helper.TempDir(), "msg00000.?01"), FindFiles::FindFilesType::files);
  auto f = ff.begin();
  EXPECT_EQ("msg00000.001", f->name);
  ++f;
  EXPECT_EQ(f, ff.end());
}

TEST(FindFileTest, Smoke) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("FOO", "");
  EXPECT_TRUE(FindFile(FilePath(helper.TempDir(), "FOO")));
  EXPECT_TRUE(FindFile(FilePath(helper.TempDir(), "foo")));
  EXPECT_FALSE(FindFile(FilePath(helper.TempDir(), "bad")));
}

TEST(FindFileTest, MixedCaseRegionsFilename) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("REGIONS.843", "Charleston, South Carolina\n529\n");

  // Lowercase lookup must find the on-disk mixed/upper case name (Linux).
  auto lower = FindFile(FilePath(helper.TempDir(), "regions.843"));
  ASSERT_TRUE(lower);
  EXPECT_EQ("REGIONS.843", lower->filename().string());

  auto upper = FindFile(FilePath(helper.TempDir(), "REGIONS.843"));
  ASSERT_TRUE(upper);
  EXPECT_EQ("REGIONS.843", upper->filename().string());

  EXPECT_FALSE(FindFile(FilePath(helper.TempDir(), "regions.844")));
}

TEST(FindFileTest, MixedCaseRegionsDat) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("REGIONS.DAT", "South Carolina\n843\n");

  auto lower = FindFile(FilePath(helper.TempDir(), "regions.dat"));
  ASSERT_TRUE(lower);
  EXPECT_EQ("REGIONS.DAT", lower->filename().string());

  auto upper = FindFile(FilePath(helper.TempDir(), "REGIONS.DAT"));
  ASSERT_TRUE(upper);
  EXPECT_EQ("REGIONS.DAT", upper->filename().string());
}

TEST(FindFileTest, ExactLowercaseName) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("regions.843", "Charleston, South Carolina\n529\n");

  auto found = FindFile(FilePath(helper.TempDir(), "regions.843"));
  ASSERT_TRUE(found);
  EXPECT_EQ("regions.843", found->filename().string());

  auto upper = FindFile(FilePath(helper.TempDir(), "REGIONS.843"));
  ASSERT_TRUE(upper);
  EXPECT_EQ("regions.843", upper->filename().string());
}

TEST(WFindFileTest, FileAndDirectoryTypes) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("afile.txt", "x");
  ASSERT_TRUE(helper.Mkdir("adir"));

  // name -> {IsDirectory, IsFile}
  std::map<std::string, std::pair<bool, bool>> found;
  WFindFile fnd;
  ASSERT_TRUE(fnd.open(FilePath(helper.TempDir(), "a*"), WFindFileTypeMask::WFINDFILE_ANY));
  do {
    found[fnd.GetFileName()] = {fnd.IsDirectory(), fnd.IsFile()};
  } while (fnd.next());

  ASSERT_TRUE(found.contains("afile.txt"));
  ASSERT_TRUE(found.contains("adir"));
  EXPECT_EQ(std::make_pair(false, true), found["afile.txt"]);
  EXPECT_EQ(std::make_pair(true, false), found["adir"]);
}

TEST(WFindFileTest, ReopenReplacesEntries) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("one.txt", "");
  helper.CreateTempFile("two.dat", "");

  WFindFile fnd;
  ASSERT_TRUE(fnd.open(FilePath(helper.TempDir(), "*.txt"), WFindFileTypeMask::WFINDFILE_FILES));
  EXPECT_EQ("one.txt", fnd.GetFileName());
  ASSERT_TRUE(fnd.open(FilePath(helper.TempDir(), "*.dat"), WFindFileTypeMask::WFINDFILE_FILES));
  EXPECT_EQ("two.dat", fnd.GetFileName());
  EXPECT_FALSE(fnd.next());
  EXPECT_TRUE(fnd.close());
}

TEST(FindFiles, Size) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("a.txt", "");
  helper.CreateTempFile("b.txt", "12345");
  const FindFiles ff(FilePath(helper.TempDir(), "*.txt"), FindFiles::FindFilesType::files);
  ASSERT_EQ(2u, ff.size());
  auto f = ff.begin();
  EXPECT_EQ(0, f->size);
  ++f;
  EXPECT_EQ(5, f->size);
}

// Searches on different threads don't affect each other.
TEST(FindFiles, Concurrent) {
  wwiv::core::test::FileHelper helper;
  for (auto i = 0; i < 20; i++) {
    helper.CreateTempFile(StrCat("a", i, ".txt"), "");
    helper.CreateTempFile(StrCat("b", i, ".dat"), "");
  }
  std::vector<std::jthread> threads;
  for (const std::string mask : {"a*.txt", "b*.dat"}) {
    threads.emplace_back([&helper, mask] {
      for (auto i = 0; i < 200; i++) {
        const FindFiles ff(FilePath(helper.TempDir(), mask), FindFiles::FindFilesType::files);
        ASSERT_EQ(20u, ff.size()) << mask;
        for (const auto& f : ff) {
          ASSERT_EQ(mask.front(), f.name.front());
        }
      }
    });
  }
}
