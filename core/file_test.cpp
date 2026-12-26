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
#include "core/stl.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "core/test/wwivtest.h"
#include "fmt/format-inl.h"
#include "gtest/gtest.h"
#include <filesystem>
#include <iostream>
#include <type_traits>
#include <string>
#include <system_error>

using namespace wwiv::core;
using namespace wwiv::strings;


class FileTestDataTest : public wwiv::core::test::TestDataTest {};


// Real File Tests

TEST_F(FileTestDataTest, Length_RealFile) {
  wwiv::core::test::FileHelper helper;
  auto path = wwiv::core::FilePath(wwiv::core::test::FileHelper::TestData(), "len.txt");
  File file(path);
  ASSERT_EQ(11, file.length());
}

// Fake File Tests
TEST(FileTest, DoesNotExist) {
  wwiv::core::test::FileHelper file;
  auto tmp = file.TempDir();
  GTEST_ASSERT_NE("", tmp);
  const auto fn = FilePath(tmp, "doesnotexist");
  ASSERT_FALSE(File::Exists(fn));
}

TEST(FileTest, DoesNotExist_Static) {
  wwiv::core::test::FileHelper file;
  auto tmp = file.TempDir();
  GTEST_ASSERT_NE("", tmp);
  File dne(FilePath(tmp, "doesnotexist"));
  ASSERT_FALSE(File::Exists(dne.path()));
}

TEST(FileTest, Exists) {
  wwiv::core::test::FileHelper file;
  const auto tmp{file.TempDir()};
  GTEST_ASSERT_NE("", tmp);
  ASSERT_TRUE(file.Mkdir("newdir"));
  const auto f{FilePath(tmp, "newdir")};
  ASSERT_TRUE(File::Exists(f)) << f;
}

TEST(FileTest, ExistsWildCard) {
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile("msg00000.001", "msg00000.001");
  ASSERT_TRUE(File::Exists(path));

  auto wildcard_path = FilePath(helper.TempDir(), "msg*");
  ASSERT_TRUE(File::ExistsWildcard(wildcard_path)) << path << "; w: " << wildcard_path;

  wildcard_path = FilePath(helper.TempDir(), "msg*.*");
  EXPECT_TRUE(File::ExistsWildcard(wildcard_path)) << path << "; w: " << wildcard_path;

  wildcard_path = FilePath(helper.TempDir(), "msg*.???");
  EXPECT_TRUE(File::ExistsWildcard(wildcard_path)) << path << "; w: " << wildcard_path;
}

TEST(FileTest, ExistsWildCard_Extension) {
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile("msg00000.001", "msg00000.001");
  ASSERT_TRUE(File::Exists(path));

  auto wildcard_path = FilePath(helper.TempDir(), "msg*.001").string();
  ASSERT_TRUE(File::ExistsWildcard(wildcard_path)) << path << "; w: " << wildcard_path;

  wildcard_path = FilePath(helper.TempDir(), "msg*.??1").string();
  ASSERT_TRUE(File::ExistsWildcard(wildcard_path)) << path << "; w: " << wildcard_path;
}

TEST(FileTest, Exists_Static) {
  wwiv::core::test::FileHelper file{};
  const auto tmp = file.TempDir();
  GTEST_ASSERT_NE("", tmp);
  ASSERT_TRUE(file.Mkdir("newdir"));
  const File dne(FilePath(tmp, "newdir"));
  ASSERT_TRUE(File::Exists(dne.path())) << dne.path();
}

TEST(FileTest, Exists_TrailingSlash) {
  wwiv::core::test::FileHelper file;
  const auto tmp = file.TempDir();
  GTEST_ASSERT_NE("", tmp);
  ASSERT_TRUE(file.Mkdir("newdir"));
  File dne(FilePath(tmp, "newdir"));
  const auto path = File::EnsureTrailingSlash(dne.full_pathname());
  ASSERT_TRUE(File::Exists(path)) << path;
  ASSERT_EQ(File::pathSeparatorChar, path.back());
}

TEST(FileTest, Length_Open) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeReadOnly));
  ASSERT_EQ(static_cast<long>(kHelloWorld.size()), file.length());
}

TEST(FileTest, Length_NotOpen) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  ASSERT_EQ(static_cast<long>(kHelloWorld.size()), file.length());
}

TEST(FileTest, IsDirectory_NotOpen) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  std::error_code ec;
  ASSERT_FALSE(std::filesystem::is_directory(path, ec));
  ASSERT_TRUE(std::filesystem::is_regular_file(path, ec));
}

TEST(FileTest, IsDirectory_Open) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeReadOnly));
  std::error_code ec;
  ASSERT_FALSE(std::filesystem::is_directory(path, ec));
  ASSERT_TRUE(std::filesystem::is_regular_file(path, ec));
}


TEST(FileTest, CreationTime_NotOpen) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  const auto now = time(nullptr);
  const auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  ASSERT_LE(now, File::creation_time(path));
}

TEST(FileTest, CreationTime_Open) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  time_t now = time(nullptr);
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeReadOnly));
  ASSERT_LE(now, File::creation_time(path));
}


TEST(FileTest, LastWriteTime_NotOpen) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  const auto now = time(nullptr);
  const auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  ASSERT_LE(now, file.last_write_time());
}

TEST(FileTest, LastWriteTime_Open) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  time_t now = time(nullptr);
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeReadOnly));
  ASSERT_LE(now, file.last_write_time());
}

TEST(FileTest, Read) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeReadOnly));
  char buf[255];
  ASSERT_EQ(static_cast<int>(kHelloWorld.length()), file.Read(buf, kHelloWorld.length()));
  buf[11] = 0;
  ASSERT_STREQ(kHelloWorld.c_str(), buf);
}

TEST(FileTest, GetName) {
  static const std::string kFileName = test_info_->name();
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(kFileName, "Hello World");
  File file{path};
  ASSERT_EQ(kFileName, file.path().filename().string());
}

TEST(FileTest, EnsureTrailingSlash) {
  const auto single_slash = fmt::format("temp{}", File::pathSeparatorChar);
  const auto double_slash =
      fmt::format("temp{}{}", File::pathSeparatorChar, File::pathSeparatorChar);
  const std::string no_slash = "temp";

  EXPECT_EQ(single_slash, File::EnsureTrailingSlash(single_slash));

  EXPECT_EQ(double_slash, File::EnsureTrailingSlash(double_slash));

  EXPECT_EQ(single_slash, File::EnsureTrailingSlash(no_slash));
}

TEST(FileTest, CurrentDirectory) {
  char buf[MAX_PATH];
  char* expected = getcwd(buf, MAX_PATH);
  const auto actual = File::current_directory().string();
  EXPECT_STREQ(expected, actual.c_str());
}

TEST(FileTest, SetCurrentDirectory) {
  char buf[MAX_PATH];
  char* expected = getcwd(buf, MAX_PATH);
  const auto original_dir = File::current_directory().string();
  ASSERT_STREQ(expected, original_dir.c_str());

  wwiv::core::test::FileHelper helper;
  File::set_current_directory(helper.TempDir());
  EXPECT_EQ(helper.TempDir(), File::current_directory().string());

  File::set_current_directory(original_dir);
}

TEST(FileTest, MakeAbsolutePath_Relative) {
  static const std::string kFileName{test_info_->name()};
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(kFileName, "Hello World");

  const auto relative = File::absolute(helper.TempDir().string(), kFileName);
  EXPECT_EQ(path, relative);
}

TEST(FileTest, MakeAbsolutePath_AlreadyAbsolute) {
  static const std::string kFileName = test_info_->name();
  wwiv::core::test::FileHelper helper;
  const auto expected = helper.CreateTempFile(kFileName, "Hello World");

  const auto path = File::absolute(helper.TempDir().string(), expected.string());
  EXPECT_EQ(expected, path);
}

TEST(FileTest, MakeAbsolutePath_AlreadyAbsolute_Returning) {
  static const std::string kFileName = test_info_->name();
  wwiv::core::test::FileHelper helper;
  const auto expected = helper.CreateTempFile(kFileName, "Hello World");

  const auto path = File::absolute(helper.TempDir().string(), expected.string());
  EXPECT_EQ(expected, path);
}

TEST(FileTest, RealPath_Same) {
  static const std::string kFileName = test_info_->name();
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(kFileName, "Hello World");

  const auto c = File::canonical(path);
  EXPECT_EQ(path, c.string());
}

TEST(FileTest, RealPath_Different) {
  static const std::string kFileName{test_info_->name()};
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(kFileName, "Hello World");

  // Add an extra ./ into the path.
  const auto suffix = FilePath(".", kFileName).string();
  const auto full = FilePath(helper.TempDir(), suffix);
  const auto canonical = File::canonical(full);
  EXPECT_EQ(path, canonical) << "Canonical: " << canonical;
}

TEST(FileTest, mkdir) {
  const wwiv::core::test::FileHelper helper{};
  const auto path = FilePath(helper.TempDir(), "a");
  const auto l = FilePath("b", "c").string();

  const auto path_missing_middle = FilePath(path, l);
  ASSERT_FALSE(File::Exists(path));

  ASSERT_TRUE(File::mkdir(path));
  ASSERT_TRUE(File::mkdir(path));                 // 2nd time should still return true.
  EXPECT_FALSE(File::mkdir(path_missing_middle)); // Can't create missing path elements.

  ASSERT_TRUE(File::Exists(path));
}

TEST(FileTest, mkdirs) {
  wwiv::core::test::FileHelper helper;
  const auto f = FilePath(helper.TempDir(), "a");
  const auto l = FilePath("b", "c");
  const auto path = FilePath(f, l.string());
  ASSERT_FALSE(File::Exists(path));

  ASSERT_TRUE(File::mkdirs(path));
  ASSERT_TRUE(File::mkdirs(path));

  ASSERT_TRUE(File::Exists(path));
}

TEST(FileTest, Stream) {
  wwiv::core::test::FileHelper file{};
  File f(FilePath(file.TempDir(), "newdir"));
  std::stringstream s;
  s << f;
  ASSERT_EQ(f.full_pathname(), s.str());
}

TEST(FileTest, IsOpen_Open) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeReadOnly));
  EXPECT_TRUE(file.IsOpen());
  EXPECT_TRUE(static_cast<bool>(file));
}

TEST(FileTest, IsOpen_NotOpen) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  File file(path.concat("DNE"));
  EXPECT_FALSE(file.IsOpen());
  EXPECT_FALSE(file);
}

TEST(FileTest, Seek) {
  static const std::string kContents = "0123456789";
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(test_info_->name(), kContents);
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeReadOnly));

  EXPECT_EQ(0, file.Seek(0, File::Whence::begin));
  char c{};
  file.Read(&c, 1);
  EXPECT_EQ('0', c);

  EXPECT_EQ(3, file.Seek(2, File::Whence::current));
  file.Read(&c, 1);
  EXPECT_EQ('3', c);

  EXPECT_EQ(static_cast<File::size_type>(kContents.size()), file.Seek(0, File::Whence::end));
  EXPECT_EQ(0, file.Read(&c, 1));
}

TEST(FileTest, CurrentPosition) {
  static const std::string kContents = "0123456789";
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(test_info_->name(), kContents);
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeReadOnly));

  EXPECT_EQ(3, file.Seek(3, File::Whence::begin));
  EXPECT_EQ(3, file.current_position());

  EXPECT_EQ(static_cast<int>(kContents.size()), file.Seek(0, File::Whence::end));
  EXPECT_EQ(static_cast<int>(kContents.size()), file.current_position());
}

TEST(FileTest, FsCopyFile) {
  wwiv::core::test::FileHelper file;
  auto tmp = file.TempDir();
  GTEST_ASSERT_NE("", tmp);
  ASSERT_TRUE(file.Mkdir("newdir"));
  auto from = FilePath(tmp, "f1");
  File f(from);
  ASSERT_TRUE(f.Open(File::modeWriteOnly | File::modeCreateFile));
  f.Write("ok");
  f.Close();
  ASSERT_TRUE(File::Exists(f.path())) << f.full_pathname();

  auto to = FilePath(tmp, "f2");
  std::error_code ec;
  EXPECT_FALSE(File::Exists(to.string()));
  copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
  EXPECT_TRUE(File::Exists(to.string()));
}

TEST(FileTest, CopyFile) {
  wwiv::core::test::FileHelper file;
  auto tmp = file.TempDir();
  GTEST_ASSERT_NE("", tmp);
  ASSERT_TRUE(file.Mkdir("newdir"));
  auto f1 = FilePath(tmp, "f1");
  File f(f1);
  ASSERT_TRUE(f.Open(File::modeWriteOnly | File::modeCreateFile));
  f.Write("ok");
  f.Close();
  ASSERT_TRUE(File::Exists(f.path())) << f.full_pathname();

  auto f2 = FilePath(tmp, "f2");
  EXPECT_FALSE(File::Exists(f2));
  File::Copy(f1, f2);
  EXPECT_TRUE(File::Exists(f2));
}

TEST(FileTest, MoveFile) {
  wwiv::core::test::FileHelper file;
  auto tmp = file.TempDir();
  GTEST_ASSERT_NE("", tmp);
  ASSERT_TRUE(file.Mkdir("newdir"));
  auto f1 = FilePath(tmp, "f1");
  File f(f1);
  ASSERT_TRUE(f.Open(File::modeWriteOnly | File::modeCreateFile));
  f.Write("ok");
  f.Close();
  ASSERT_TRUE(File::Exists(f.path())) << f.full_pathname();

  auto f2 = FilePath(tmp, "f2");
  EXPECT_TRUE(File::Exists(f1)) << f1;
  EXPECT_FALSE(File::Exists(f2));
  File::Move(f1, f2);
  EXPECT_TRUE(File::Exists(f2));
  EXPECT_FALSE(File::Exists(f1));
}

TEST(FileTest, RenameNoReplace_DestinationMissing) {
  wwiv::core::test::FileHelper file;
  const auto f1 = file.CreateTempFile("rnr1", "source");
  const auto f2 = FilePath(file.TempDir(), "rnr2");
  ASSERT_FALSE(File::Exists(f2));
  EXPECT_TRUE(File::RenameNoReplace(f1, f2));
  EXPECT_FALSE(File::Exists(f1));
  EXPECT_EQ("source", file.ReadFile(f2));
}

TEST(FileTest, RenameNoReplace_DestinationExists) {
  wwiv::core::test::FileHelper file;
  const auto f1 = file.CreateTempFile("rnr1", "source");
  const auto f2 = file.CreateTempFile("rnr2", "destination");
  EXPECT_FALSE(File::RenameNoReplace(f1, f2));
  // Neither file is changed.
  EXPECT_EQ("source", file.ReadFile(f1));
  EXPECT_EQ("destination", file.ReadFile(f2));
}

TEST(FileTest, RenameNoReplace_SourceMissing) {
  wwiv::core::test::FileHelper file;
  const auto f1 = FilePath(file.TempDir(), "rnr-missing");
  const auto f2 = FilePath(file.TempDir(), "rnr2");
  EXPECT_FALSE(File::RenameNoReplace(f1, f2));
  EXPECT_FALSE(File::Exists(f1));
  EXPECT_FALSE(File::Exists(f2));
}

TEST(FileTest, RenameNoReplace_SameName) {
  wwiv::core::test::FileHelper file;
  const auto f1 = file.CreateTempFile("rnr1", "source");
  EXPECT_FALSE(File::RenameNoReplace(f1, f1));
  EXPECT_EQ("source", file.ReadFile(f1));
}

TEST(FileTest, Remove_String) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  ASSERT_TRUE(File::Exists(path));
  File::Remove(path.string());
  EXPECT_FALSE(File::Exists(path));
}

TEST(FileTest, Remove_Path) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);
  ASSERT_TRUE(File::Exists(path));
  File::Remove(path);
  EXPECT_FALSE(File::Exists(path));
}

TEST(FileTest, Free) {
  const wwiv::core::test::FileHelper file;
  const auto& tmp = file.TempDir();

  const auto fs = File::freespace_for_path(tmp);
  EXPECT_GT(fs, 0);
}

TEST(FileTest, Move_Ctor) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);

  File f(path);
  ASSERT_TRUE(f.Open(File::modeReadOnly));
  ASSERT_TRUE(f.IsOpen());
  ASSERT_NE(-1, f.handle());

  auto f2(std::move(f));
  ASSERT_TRUE(f2.IsOpen());
  ASSERT_NE(-1, f2.handle());

  ASSERT_FALSE(f.IsOpen());  // NOLINT
  ASSERT_EQ(-1, f.handle());
}

TEST(FileTest, Move_Operator) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper helper;
  auto path = helper.CreateTempFile(test_info_->name(), kHelloWorld);

  File f(path);
  ASSERT_TRUE(f.Open(File::modeReadOnly));
  ASSERT_TRUE(f.IsOpen());
  ASSERT_NE(-1, f.handle());

  File f2(path);
  f2 = std::move(f);
  ASSERT_TRUE(f2.IsOpen());
  ASSERT_NE(-1, f2.handle());

  ASSERT_FALSE(f.IsOpen());  // NOLINT
  ASSERT_EQ(-1, f.handle());
}

TEST(FileSystemTest, Empty) {
  const std::filesystem::path p{""};
  ASSERT_TRUE(p.empty());
}

TEST(FileSystemTest, Path_IsDir) {
  const wwiv::core::test::FileHelper file;
  const auto& tmp = file.TempDir();
  auto p{tmp};
  std::cerr << p << std::endl;
  ASSERT_TRUE(std::filesystem::is_directory(p));
}

TEST(FileSystemTest, Path_WithoutDir) {
  std::filesystem::path p{"hello.txt"};
  EXPECT_FALSE(wwiv::stl::contains(p.string(), File::pathSeparatorChar)) << "p: " << p.string();
}

TEST(FileSystemTest, Path_WithWildCard) {
  std::filesystem::path p{"hello.*"};
  EXPECT_FALSE(wwiv::stl::contains(p.string(), File::pathSeparatorChar)) << "p: " << p.string();
  EXPECT_TRUE(p.string().ends_with("hello.*")) << "p: " << p.string();
}

TEST(FileSystemTest, PathFilePath_Nested) {
  auto p = FilePath("foo", FilePath("bar", "baz"));
  auto expected = StrCat("foo", File::pathSeparatorChar, "bar", File::pathSeparatorChar, "baz");
  EXPECT_EQ(expected, p.string());
}

TEST(FileTest, Mode_IsTypeSafe) {
  static_assert(!std::is_convertible_v<int, File::Mode>);
  static_assert(!std::is_convertible_v<File::Mode, int>);
  static_assert(!std::is_convertible_v<File::Share, File::Mode>);
  static_assert(std::is_same_v<decltype(File::modeBinary | File::modeReadOnly), File::Mode>);
  auto mode = File::modeBinary;
  mode |= File::modeCreateFile;
  EXPECT_EQ(File::modeCreateFile, mode & File::modeCreateFile);
  EXPECT_EQ(File::Mode{}, mode & File::modeTruncate);
}

TEST(FileTest, Open_CombinedModes) {
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFilePath("modes.dat");
  {
    File f(path);
    ASSERT_TRUE(f.Open(File::modeBinary | File::modeReadWrite | File::modeCreateFile |
                       File::modeTruncate));
    EXPECT_EQ(3, f.Write("abc"));
  }
  File f(path);
  ASSERT_TRUE(f.Open(File::modeBinary | File::modeReadOnly, File::shareDenyNone));
  char buf[4]{};
  EXPECT_EQ(3, f.Read(buf, 3));
  EXPECT_STREQ("abc", buf);
}

TEST(FileTest, Open_Missing_ReturnsError) {
  wwiv::core::test::FileHelper helper;
  File f(helper.CreateTempFilePath("missing.dat"));
  const auto r = f.Open(File::modeBinary | File::modeReadOnly);
  ASSERT_FALSE(r);
  EXPECT_EQ(r.error(), std::errc::no_such_file_or_directory);
  EXPECT_FALSE(r.error().message().empty());
  EXPECT_FALSE(f.IsOpen());
}

// The first open fails with EEXIST and is retried; the error returned must still be
// EEXIST, not whatever errno the retry path left behind.
TEST(FileTest, Open_Exclusive_Existing_ReturnsFileExists) {
  wwiv::core::test::FileHelper helper;
  File f(helper.CreateTempFile("exists.txt", "x"));
  const auto r = f.Open(File::modeBinary | File::modeReadWrite | File::modeCreateFile |
                        File::modeExclusive);
  ASSERT_FALSE(r);
  EXPECT_EQ(r.error(), std::errc::file_exists);
  EXPECT_FALSE(f.IsOpen());
}

TEST(FileTest, Open_Success_HasValue) {
  wwiv::core::test::FileHelper helper;
  File f(helper.CreateTempFile("present.txt", "x"));
  const auto r = f.Open(File::modeBinary | File::modeReadOnly);
  EXPECT_TRUE(r.has_value());
  EXPECT_TRUE(f.IsOpen());
}

#ifndef _WIN32
TEST(FileTest, SetFilePermissions_ReadWrite) {
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile("perms.txt", "x");
  namespace fs = std::filesystem;
  fs::permissions(path, fs::perms::owner_read);
  ASSERT_TRUE(File::SetFilePermissions(path, File::permReadWrite));
  const auto perms = fs::status(path).permissions();
  EXPECT_NE(fs::perms::none, perms & fs::perms::owner_read);
  EXPECT_NE(fs::perms::none, perms & fs::perms::owner_write);
  EXPECT_EQ(fs::perms::none, perms & fs::perms::others_write);
}
#endif
