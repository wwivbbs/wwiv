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
#include "gtest/gtest.h"

#include "bbs/received_files.h"
#include "core/file.h"
#include "core/test/file_helper.h"

#include <filesystem>
#include <string>

using namespace wwiv::bbs;
using wwiv::core::File;
using wwiv::core::FilePath;
using wwiv::core::test::FileHelper;

TEST(ReceivedFilesTest, FindReceivedFile_Exact) {
  FileHelper helper;
  const auto path = helper.CreateTempFile("up.bin", "data");
  EXPECT_TRUE(find_received_file(path));
  EXPECT_TRUE(File::Exists(path));
}

TEST(ReceivedFilesTest, FindReceivedFile_OtherCase_Renamed) {
  FileHelper helper;
  const auto sent = helper.CreateTempFile("UP.BIN", "data");
  const auto want = FilePath(sent.parent_path(), "up.bin");
  EXPECT_TRUE(find_received_file(want));
  EXPECT_TRUE(File::Exists(want));
  EXPECT_EQ("data", helper.ReadFile(want));
}

TEST(ReceivedFilesTest, FindReceivedFile_Missing) {
  FileHelper helper;
  helper.CreateTempFile("other.bin", "data");
  EXPECT_FALSE(find_received_file(FilePath(helper.TempDir(), "up.bin")));
}

TEST(ReceivedFilesTest, MoveReceivedFile_OtherName) {
  FileHelper helper;
  const auto sent = helper.CreateTempFile("mine.txt", "data");
  const auto want = FilePath(helper.TempDir(), "up.bin");
  EXPECT_TRUE(move_received_file({sent}, want));
  EXPECT_FALSE(File::Exists(sent));
  EXPECT_EQ("data", helper.ReadFile(want));
}

TEST(ReceivedFilesTest, MoveReceivedFile_PrefersSameName) {
  FileHelper helper;
  const auto other = helper.CreateTempFile("other.bin", "other");
  ASSERT_TRUE(helper.Mkdir("sent"));
  const auto sent = helper.CreateTempFile("sent/UP.BIN", "data");
  const auto want = FilePath(helper.TempDir(), "up.bin");
  EXPECT_TRUE(move_received_file({other, sent}, want));
  EXPECT_EQ("data", helper.ReadFile(want));
  EXPECT_TRUE(File::Exists(other));
}

TEST(ReceivedFilesTest, MoveReceivedFile_NotMoved) {
  FileHelper helper;
  const auto one = helper.CreateTempFile("one.bin", "1");
  const auto two = helper.CreateTempFile("two.bin", "2");
  const auto want = FilePath(helper.TempDir(), "up.bin");
  EXPECT_FALSE(move_received_file({}, want));
  // It can't tell which one the caller meant.
  EXPECT_FALSE(move_received_file({one, two}, want));
  EXPECT_FALSE(move_received_file({one}, FilePath(helper.TempDir(), "missing/up.bin")));
  EXPECT_FALSE(File::Exists(want));
  EXPECT_TRUE(File::Exists(one));
}

#ifndef _WIN32
TEST(ReceivedFilesTest, LowercaseReceivedFiles) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  helper.CreateTempFile("BATCHUP.BIN", "one");
  helper.CreateTempFile("MiXed.Zip", "two");
  helper.CreateTempFile("lower.txt", "three");

  EXPECT_EQ(2, lowercase_received_files(dir));
  EXPECT_EQ("one", helper.ReadFile(FilePath(dir, "batchup.bin")));
  EXPECT_EQ("two", helper.ReadFile(FilePath(dir, "mixed.zip")));
  EXPECT_EQ("three", helper.ReadFile(FilePath(dir, "lower.txt")));
  EXPECT_FALSE(File::Exists(FilePath(dir, "BATCHUP.BIN")));
}

TEST(ReceivedFilesTest, LowercaseReceivedFiles_LeavesClash) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  helper.CreateTempFile("UP.BIN", "new");
  helper.CreateTempFile("up.bin", "old");

  EXPECT_EQ(0, lowercase_received_files(dir));
  EXPECT_EQ("new", helper.ReadFile(FilePath(dir, "UP.BIN")));
  EXPECT_EQ("old", helper.ReadFile(FilePath(dir, "up.bin")));
}
#endif
