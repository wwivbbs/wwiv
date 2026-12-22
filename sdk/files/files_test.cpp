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
#include "core/datafile.h"
#include "core/fake_clock.h"


#include "gtest/gtest.h"

#include "core/file.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/files/files.h"
#include "sdk/sdk_helper.h"
#include "sdk/files/filesapi_helper.h"
#include <clocale>
#include <filesystem>
#include <string>

using namespace std;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::files;
using namespace wwiv::strings;


class FilesTest : public testing::Test {
public:
  FilesTest() : api_(helper.datadir()), api_helper_(&api_) {
    files_.emplace_back(ul("FILE0001.ZIP", "", 1234));
    files_.emplace_back(ul("FILE0002.ZIP", "", 2345));
    files_.emplace_back(ul("FILE0003.ZIP", "", 3456));
  }

  void SetUp() override {
    helper.SetUp();
  }

  [[nodiscard]] std::filesystem::path path_for(const std::string& filename) const {
    return FilePath(helper.config().datadir(), StrCat(filename, ".dir"));
  }

  [[nodiscard]] std::vector<uploadsrec> read_dir(const std::string& filename) const {
    DataFile<uploadsrec> file(path_for(filename));
    if (!file) {
      return {};
    }
    std::vector<uploadsrec> v;
    if (!file.ReadVector(v)) {
      return {};
    }
    return v;
  }

  SdkHelper helper;
  FileApi api_;
  FilesApiHelper api_helper_;
  std::vector<FileRecord> files_;
};

TEST_F(FilesTest, Smoke) {
  const string name = test_info_->name();
  auto area = api_helper_.CreateAndPopulate(name, {});
  ASSERT_TRUE(area);
  EXPECT_EQ(0, area->number_of_files());
}

TEST_F(FilesTest, Create) {
  const string name = test_info_->name();

  FileApi api(helper.datadir());
  ASSERT_FALSE(File::Exists(path_for(name)));
  ASSERT_TRUE(api.Create(name));
  EXPECT_TRUE(File::Exists(path_for(name)));
}

TEST_F(FilesTest, Header) {
  const string name = test_info_->name();

  const auto dt = DateTime::now() - std::chrono::hours(1000);
  api_.set_clock(std::make_unique<FakeClock>(dt));
  auto area = api_helper_.CreateAndPopulate(name, {});
  auto& h = area->header();
  EXPECT_EQ(h.u().daten, dt.to_daten_t());
  EXPECT_EQ(0u, h.u().numbytes);
}

TEST_F(FilesTest, Add) {
  const string name = test_info_->name();
  FileRecord f{ul("FILENAME.ZIP", "", 1234)};
  {
    auto area = api_helper_.CreateAndPopulate(name, {f});
    ASSERT_EQ(1, area->number_of_files());
    area->Close();
  }

  auto cu = read_dir(name);
  EXPECT_EQ(2, wwiv::stl::ssize(cu));
  EXPECT_STREQ(f.u().filename, cu.at(1).filename);
}

TEST_F(FilesTest, Add_ExtendedDescription) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  auto area = api_helper_.CreateAndPopulate(name, {});

  ASSERT_TRUE(area->AddFile(f1, "Hello"));
  auto opos = area->FindFile(f1);
  ASSERT_TRUE(opos);
  auto af = area->ReadFile(opos.value());
  EXPECT_TRUE(af.has_extended_description());
  EXPECT_STREQ("Hello", area->ReadExtendedDescriptionAsString(af).value().c_str());
}

TEST_F(FilesTest, Add_Order) {
  const string name = test_info_->name();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2});
  ASSERT_EQ(2, area->number_of_files());

  EXPECT_EQ(area->ReadFile(1).aligned_filename(), "FILE0002.ZIP");
  EXPECT_EQ(area->ReadFile(2).aligned_filename(), "FILE0001.ZIP");
}


TEST_F(FilesTest, Add_Sort_FileName_Asc) {
  const string name = test_info_->name();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f3, f2});

  ASSERT_TRUE(area->Sort(FileAreaSortType::FILENAME_ASC));
  area->Save();

  EXPECT_EQ(area->ReadFile(1).aligned_filename(), "FILE0001.ZIP");
  EXPECT_EQ(area->ReadFile(2).aligned_filename(), "FILE0002.ZIP");
  EXPECT_EQ(area->ReadFile(3).aligned_filename(), "FILE0003.ZIP");
}

TEST_F(FilesTest, Add_Sort_FileName_Desc) {
  const string name = test_info_->name();

  FileRecord f1{ul("FILE0001.ZIP", "", 1234)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f3, f2});

  ASSERT_TRUE(area->Sort(FileAreaSortType::FILENAME_DESC));
  EXPECT_TRUE(area->Save());

  EXPECT_EQ(area->ReadFile(1).aligned_filename(), "FILE0003.ZIP");
  EXPECT_EQ(area->ReadFile(2).aligned_filename(), "FILE0002.ZIP");
  EXPECT_EQ(area->ReadFile(3).aligned_filename(), "FILE0001.ZIP");
}

TEST_F(FilesTest, Add_Sort_FileDate_Asc) {
  const string name = test_info_->name();

  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 100)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 200)};
  auto area = api_helper_.CreateAndPopulate(name, {f2, f1, f3});

  ASSERT_TRUE(area->Sort(FileAreaSortType::DATE_ASC));
  EXPECT_TRUE(area->Save());

  EXPECT_EQ(area->ReadFile(1).aligned_filename(), "FILE0003.ZIP");
  EXPECT_EQ(area->ReadFile(2).aligned_filename(), "FILE0002.ZIP");
  EXPECT_EQ(area->ReadFile(3).aligned_filename(), "FILE0001.ZIP");
}

TEST_F(FilesTest, Add_Sort_FileDate_Desc) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 200)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 100)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2, f3});

  ASSERT_TRUE(area->Sort(FileAreaSortType::DATE_DESC));
  area->Save();

  EXPECT_EQ(area->ReadFile(1).aligned_filename(), "FILE0001.ZIP");
  EXPECT_EQ(area->ReadFile(2).aligned_filename(), "FILE0003.ZIP");
  EXPECT_EQ(area->ReadFile(3).aligned_filename(), "FILE0002.ZIP");
}

TEST_F(FilesTest, DeleteFile) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 200)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 100)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2, f3});

  auto pos = area->FindFile(f1);
  ASSERT_EQ(3, pos.value());
  EXPECT_TRUE(area->DeleteFile(f1, pos.value()));
}

TEST_F(FilesTest, DeleteFile_WrongFile) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 200)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 100)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2, f3});

  auto pos = area->FindFile(f1);
  EXPECT_FALSE(area->DeleteFile(f3, pos.value()));
}

TEST_F(FilesTest, DeleteFile_Ext) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 200)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 100)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2, f3});

  auto pos = area->FindFile(f1);
  ASSERT_EQ(3, pos.value());
  auto f = area->ReadFile(pos.value());
  EXPECT_FALSE(f.has_extended_description());

  EXPECT_TRUE(area->AddExtendedDescription(f, pos.value(), "Hello"));
  f = area->ReadFile(pos.value());
  EXPECT_TRUE(f.has_extended_description());
  auto o = area->ext_desc().value()->ReadExtended(f);
  EXPECT_TRUE(o.has_value());
  EXPECT_STREQ("Hello", o.value().c_str());

  // Try to delete the wrong one
  EXPECT_FALSE(area->DeleteExtendedDescription(f3, pos.value()));

  EXPECT_TRUE(area->DeleteFile(pos.value()));

  EXPECT_FALSE(area->ext_desc().value()->ReadExtended("FILE0001.ZIP"));
}

TEST_F(FilesTest, DeleteExtendedDescription) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 200)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 100)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2, f3});

  auto pos = area->FindFile(f1);
  EXPECT_TRUE(area->AddExtendedDescription(f1, pos.value(), "Hello"));
  EXPECT_STREQ("Hello", area->ext_desc().value()->ReadExtended(f1).value().c_str());

  // Try to delete the wrong one
  EXPECT_FALSE(area->DeleteExtendedDescription(f3, pos.value()));
  // Delete the right one
  EXPECT_TRUE(area->DeleteExtendedDescription(f1, pos.value()));
  EXPECT_FALSE(area->ext_desc().value()->ReadExtended(f1).has_value());
}

TEST_F(FilesTest, FindFile) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 200)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 100)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2, f3});

  EXPECT_EQ(3, area->FindFile(f1).value());
  EXPECT_EQ(2, area->FindFile(f2).value());
}

TEST_F(FilesTest, SearchFile) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 200)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 100)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2, f3});

  EXPECT_EQ(1, area->SearchFile("F???????.ZIP").value());
  EXPECT_EQ(1, area->SearchFile("F???????.ZIP", 1).value());
  EXPECT_EQ(3, area->SearchFile("FILE0001.ZIP").value());
  EXPECT_EQ(2, area->SearchFile("F???????.ZIP", 2).value());
  EXPECT_FALSE(area->SearchFile("F???????.ZIP", 4).has_value());
}

TEST_F(FilesTest, UpdateFile) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  FileRecord f2{ul("FILE0002.ZIP", "", 1234, now - 200)};
  FileRecord f3{ul("FILE0003.ZIP", "", 1234, now - 100)};
  auto area = api_helper_.CreateAndPopulate(name, {f1, f2, f3});

  auto pos = area->FindFile(f1);
  f1.set_filename("foo.zip");
  EXPECT_TRUE(area->UpdateFile(f1, pos.value()));

  const auto f = area->ReadFile(pos.value());
  EXPECT_EQ(f.aligned_filename(), "FOO     .ZIP");
}

TEST_F(FilesTest, Update_ExtendedDescription) {
  const string name = test_info_->name();
  const auto now = DateTime::now().to_daten_t();
  FileRecord f1{ul("FILE0001.ZIP", "", 1234, now)};
  auto area = api_helper_.CreateAndPopulate(name, {f1});

  auto opos = area->FindFile(f1);
  const auto pos = opos.value();
  f1.set_numbytes(4321);
  ASSERT_TRUE(area->UpdateFile(f1, pos, "Hello"));
  ASSERT_TRUE(opos);
  auto af = area->ReadFile(opos.value());
  EXPECT_TRUE(af.has_extended_description());
  EXPECT_STREQ("Hello", area->ReadExtendedDescriptionAsString(af).value().c_str());
}

/////////////////////////////////////////////////////////////////////////////
//
// FileRecordTest
//

TEST(FileRecordTest, Smoke) {
  FileRecord f(ul("foo.bar", "desc", 12345));

  EXPECT_EQ("FOO     .BAR", f.aligned_filename());
  EXPECT_EQ("foo.bar", f.unaligned_filename());
}

TEST(FileRecordTest, Set_FileName) {
  FileRecord f(ul("foo.bar", "desc", 12345));
  ASSERT_TRUE(f.set_filename("bar.baz"));

  EXPECT_EQ("BAR     .BAZ", f.aligned_filename());
  EXPECT_EQ("bar.baz", f.unaligned_filename());
}

// A damaged .dir record can hold bytes that aren't UTF-8. On Windows, where
// the BBS runs with a UTF-8 C locale, std::filesystem threw on them and the
// file listing ended the session (#1869).
TEST(FileRecordTest, FilePath_NotUtf8) {
  uploadsrec u{};
  // 0xAA is '¬' in CP437, and never valid on its own in UTF-8.
  to_char_array(u.filename, "_C\xaaW.ZIP");
  const FileRecord f(u);
  const std::filesystem::path dir("dir");
#ifdef _WIN32
  const std::string saved = std::setlocale(LC_CTYPE, nullptr);
  std::setlocale(LC_CTYPE, ".UTF-8");
#endif
  std::filesystem::path p1;
  std::filesystem::path p2;
  EXPECT_NO_THROW(p1 = FilePath(dir, f));
  EXPECT_NO_THROW(p2 = FilePath(dir, FileName(u.filename)));
#ifdef _WIN32
  std::setlocale(LC_CTYPE, saved.c_str());
  EXPECT_NE(std::wstring::npos, p1.filename().wstring().find(L'\u00ac'));
#else
  EXPECT_NE(std::string::npos, p1.filename().string().find('\xaa'));
#endif
  EXPECT_EQ(p1, p2);
}

/////////////////////////////////////////////////////////////////////////////
//
// FileAlignTest
//

TEST(FileAlignTest, Align) {
  EXPECT_EQ("        .   ", align(""));
  EXPECT_EQ("X       .   ", align("x"));
  EXPECT_EQ("X       .Z  ", align("x.z"));
  EXPECT_EQ("X       .ZZ ", align("x.zz"));
  EXPECT_EQ("X       .ZZ ", align("x  x.zz"));
  EXPECT_EQ("FILENAME.ZIP", align("FILENAME.ZIP"));
  EXPECT_EQ("FILENAME.ZIP", align("filename.zip"));
}

TEST(FileAlignTest, Align_WildCard) {
  EXPECT_EQ("X???????.Z  ", align("x*.z"));
  EXPECT_EQ("X?      .Z  ", align("x?.z"));
  EXPECT_EQ("FILENAME.Z??", align("filename.z*"));
  EXPECT_EQ("FILENAME.Z? ", align("filename.z?"));
}

// The name is cut to 8 characters and the extension (after the last '.') to
// 3; a name with more than one '.' keeps the earlier ones in its name.
TEST(FileAlignTest, Align_Truncates) {
  EXPECT_EQ("AVERYLON.ZIP", align("averylongname.zip"));
  EXPECT_EQ("X       .ZIP", align("x.zipfile"));
  EXPECT_EQ("FILE.TAR.GZ ", align("file.tar.gz"));
  EXPECT_EQ("FILE    .   ", align("file."));
  EXPECT_EQ("X       .ZIP", align("x .zip"));
}

// Names starting with '.', or with a path or device character, align to a
// blank name.
TEST(FileAlignTest, Align_Invalid) {
  EXPECT_EQ("        .   ", align(".hidden"));
  EXPECT_EQ("        .   ", align("dir/file.zip"));
  EXPECT_EQ("        .   ", align("dir\\file.zip"));
  EXPECT_EQ("        .   ", align("c:file.zip"));
  EXPECT_EQ("        .   ", align("a<b"));
  EXPECT_EQ("        .   ", align("a>b"));
  EXPECT_EQ("        .   ", align("a|b"));
}

// After a '*' every character is '?'; after a space in the name, every
// character is a space until a '*'.
TEST(FileAlignTest, Align_WildCardAndSpace) {
  EXPECT_EQ("????????.???", align("*.*"));
  EXPECT_EQ("A???????.Z  ", align("a* b.z"));
  EXPECT_EQ("A  ?????.Z  ", align("a b*.z"));
  EXPECT_EQ("A       .Z  ", align("a bc.z"));
  EXPECT_EQ("A?C     .Z  ", align("a?c.z"));
}

// Names and extensions longer than the old 40-character buffers, which
// align() used to overflow, are cut like any other.
TEST(FileAlignTest, Align_Long) {
  const std::string name(100, 'n');
  const std::string ext(100, 'e');
  EXPECT_EQ("NNNNNNNN.EEE", align(name + "." + ext));
  EXPECT_EQ("NNNNNNNN.   ", align(name));
  EXPECT_EQ("X       .EEE", align("x." + ext));
  EXPECT_EQ("NNNNNNNN.ZIP", align(std::string(5000, 'n') + ".zip"));
}

TEST(FileAlignTest, UnAlign) {
  EXPECT_EQ(unalign("        .   "), "");
  EXPECT_EQ(unalign("X       .   "), "x");
  EXPECT_EQ(unalign("X       .Z  "), "x.z");
  EXPECT_EQ(unalign("X       .ZZ "), "x.zz");
  EXPECT_EQ(unalign("FILENAME.ZIP"), "filename.zip");
}

/////////////////////////////////////////////////////////////////////////////
//
// FileName
//

TEST(FileNameTest, Smoke) {
  const FileName f("FOO     .BAR");

  EXPECT_EQ("FOO     .BAR", f.aligned_filename());
  EXPECT_EQ("foo.bar", f.unaligned_filename());
  EXPECT_EQ("FOO", f.basename());
  EXPECT_EQ("BAR", f.extension());
}