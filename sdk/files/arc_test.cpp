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
#include "core/test/file_helper.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <cstring>
#include <filesystem>
#include <fstream>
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

namespace {

class FindArcrecTest : public ::testing::Test {
protected:
  std::filesystem::path Write(const std::string& name, const std::string& data) {
    const auto path = helper_.TempDir() / name;
    std::ofstream f(path, std::ios::binary);
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
    EXPECT_TRUE(f.good());
    return path;
  }

  wwiv::core::test::FileHelper helper_;
  std::vector<arcrec> arcs_{make_arc("ZIP", "PkZip"), make_arc("ARC", "PkPak"),
                            make_arc("TGZ", "Tar/Gzip"), make_arc("7Z", "7z")};
  const std::string unknown_{"\x1f\x8b\x08"
                             "compressed gzip data"};
  const std::string seven_zip_{"\x37\x7a\xbc\xaf\x27\x1c"
                               "remaining 7z data"};
  const std::string zip_{"PK\x03\x04"
                         "remaining zip data"};
};

} // namespace

TEST_F(FindArcrecTest, UnknownSignatureFallsBackToExtension) {
  for (const auto* name : {"archive.tgz", "ARCHIVE2.TGZ", "archive3.Tgz"}) {
    const auto path = Write(name, unknown_);
    const auto arc = find_arcrec(arcs_, path);
    ASSERT_TRUE(arc.has_value()) << name;
    EXPECT_STREQ("TGZ", arc->extension) << name;

    const auto with_default = find_arcrec(arcs_, path, "ZIP");
    ASSERT_TRUE(with_default.has_value()) << name;
    EXPECT_STREQ("TGZ", with_default->extension) << name;
  }
}

TEST_F(FindArcrecTest, CustomArchiverAndFilesStartingWithP) {
  auto arcs = arcs_;
  arcs.push_back(make_arc("XZ", "XZ"));
  const auto xz = Write("archive.xz", "custom archive contents");
  const auto arc = find_arcrec(arcs, xz);
  ASSERT_TRUE(arc.has_value());
  EXPECT_STREQ("XZ", arc->extension);

  const auto p = Write("archive.tgz", "plain contents starting with P");
  const auto tgz = find_arcrec(arcs, p);
  ASSERT_TRUE(tgz.has_value());
  EXPECT_STREQ("TGZ", tgz->extension);
}

TEST_F(FindArcrecTest, SevenZipSignature) {
  for (const auto* name : {"archive.7z", "archive.su0", "archive"}) {
    const auto path = Write(name, seven_zip_);
    const auto ext = determine_arc_extension(path);
    ASSERT_TRUE(ext.has_value()) << name;
    EXPECT_EQ("7Z", ext.value()) << name;
    const auto arc = find_arcrec(arcs_, path);
    ASSERT_TRUE(arc.has_value()) << name;
    EXPECT_STREQ("7Z", arc->extension) << name;
  }

  auto invalid = seven_zip_;
  invalid[2] = 'X';
  const auto path = Write("invalid", invalid);
  EXPECT_FALSE(determine_arc_extension(path).has_value());
  EXPECT_FALSE(find_arcrec(arcs_, path).has_value());
}

TEST_F(FindArcrecTest, KnownSignatureWinsOverExtension) {
  const auto path = Write("archive.tgz", zip_);
  const auto arc = find_arcrec(arcs_, path);
  ASSERT_TRUE(arc.has_value());
  EXPECT_STREQ("ZIP", arc->extension);

  const auto with_default = find_arcrec(arcs_, path, "TGZ");
  ASSERT_TRUE(with_default.has_value());
  EXPECT_STREQ("ZIP", with_default->extension);

  const auto seven = Write("seven.tgz", seven_zip_);
  const auto seven_arc = find_arcrec(arcs_, seven);
  ASSERT_TRUE(seven_arc.has_value());
  EXPECT_STREQ("7Z", seven_arc->extension);
}

TEST_F(FindArcrecTest, UnknownSignatureWithoutMatchingExtensionReturnsNullopt) {
  for (const auto* name : {"archive", "archive.", "archive.txt"}) {
    const auto path = Write(name, unknown_);
    EXPECT_FALSE(determine_arc_extension(path).has_value()) << name;
    EXPECT_FALSE(find_arcrec(arcs_, path).has_value()) << name;
  }
}

TEST_F(FindArcrecTest, MissingAndShortFilesFallBackToExtension) {
  const auto missing = helper_.TempDir() / "missing.tgz";
  const auto short_file = Write("short.tgz", "short");
  for (const auto& path : {missing, short_file}) {
    EXPECT_FALSE(determine_arc_extension(path).has_value()) << path;
    const auto arc = find_arcrec(arcs_, path);
    ASSERT_TRUE(arc.has_value()) << path;
    EXPECT_STREQ("TGZ", arc->extension) << path;

    const auto with_default = find_arcrec(arcs_, path, "ZIP");
    ASSERT_TRUE(with_default.has_value()) << path;
    EXPECT_STREQ("TGZ", with_default->extension) << path;
  }

  const auto missing_unknown = helper_.TempDir() / "missing.txt";
  const auto missing_no_ext = helper_.TempDir() / "missing";
  const auto short_unknown = Write("short.txt", "short");
  const auto short_no_ext = Write("short", "short");
  for (const auto& path : {missing_unknown, missing_no_ext, short_unknown, short_no_ext}) {
    EXPECT_FALSE(find_arcrec(arcs_, path).has_value()) << path;
  }

  const auto with_default = find_arcrec(arcs_, missing_unknown, "ZIP");
  ASSERT_TRUE(with_default.has_value());
  EXPECT_STREQ("ZIP", with_default->extension);
}

TEST_F(FindArcrecTest, ShortFileWithDefaultExtension) {
  const auto short_tgz = Write("short.tgz", "short");
  const auto tgz = find_arcrec(arcs_, short_tgz, "ZIP");
  ASSERT_TRUE(tgz.has_value());
  EXPECT_STREQ("TGZ", tgz->extension);

  for (const auto* name : {"short.txt", "short"}) {
    const auto path = Write(name, "short");
    const auto arc = find_arcrec(arcs_, path, "ZIP");
    ASSERT_TRUE(arc.has_value()) << name;
    EXPECT_STREQ("ZIP", arc->extension) << name;
  }
}

TEST_F(FindArcrecTest, KnownSignatureWithoutConfiguredArchiverReturnsNullopt) {
  const auto arcs = std::vector<arcrec>{make_arc("ZIP", "PkZip"), make_arc("TGZ", "Tar/Gzip")};
  for (const auto* name : {"archive.7z", "archive.tgz", "archive"}) {
    const auto path = Write(name, seven_zip_);
    // Don't run a different archiver on a known format.
    EXPECT_FALSE(find_arcrec(arcs, path).has_value()) << name;
    EXPECT_FALSE(find_arcrec(arcs, path, "ZIP").has_value()) << name;
  }
}

TEST_F(FindArcrecTest, DefaultExtensionWhenNothingMatches) {
  // No extension, a QWK reply packet, and an FTN network bundle.
  for (const auto* name : {"archive", "board.rep", "00010002.su0"}) {
    const auto path = Write(name, "unrecognized archive contents");
    const auto arc = find_arcrec(arcs_, path, "zip");
    ASSERT_TRUE(arc.has_value()) << name;
    EXPECT_STREQ("ZIP", arc->extension) << name;
    const auto other = find_arcrec(arcs_, path, "ARC");
    ASSERT_TRUE(other.has_value()) << name;
    EXPECT_STREQ("ARC", other->extension) << name;
    EXPECT_FALSE(find_arcrec(arcs_, path, "ZOO").has_value()) << name;
  }
}
