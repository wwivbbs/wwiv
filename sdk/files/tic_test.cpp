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
#include "gtest/gtest.h"

#include "core/datafile.h"
#include "core/file.h"
#include "core/test/file_helper.h"
#include "sdk/net/net.h"
#include "sdk/files/tic.h"

using namespace wwiv::core;
using namespace wwiv::sdk::net;

TEST(TicTest, Smoke) {
  wwiv::core::test::FileHelper helper;

  const std::string kFSXINFO = R"(
Created by HTick, written by Gabriel Plutzar
File fsxinfo.zip
Area fsx_info
Areadesc Weekly Infopacks (fsxNet, etc.)
Desc Weekly infopack for fsxNet
LDesc             ���              ���
LDesc         ���߰�� �ܰ�߰�� ��� ���
LDesc     �   ��� ۰��۰������ܰ�� ۰� net �
LDesc  �����  ��� ��� ���  �۰ ��߲���  �����
LDesc  �  ��  �����   ���  ��� ����۰�  ��� �
LDesc  � ���� ���     �۰� ��� ��� �۰ ���  �
LDesc  � ���� ���     �������  ��� ���  �   �
LDesc  � ��           ���           ��      �
LDesc  � �  fsxnet.txt  -- Info & App       �
LDesc  � �  fsxnet.xxx  -- Nodelist         �
LDesc  �    fsxnet.zaa  -- Nodelist (ZIP)   �
LDesc  � �  history.txt -- History          �
LDesc  �    systems.txt -- BBS in fsxNet    �
LDesc  �    fsxnet.na   -- Echo list        �
LDesc  �    fsx_file.na -- File echo list   �
LDesc  � �                                  �
LDesc  � ��                    ��� infopack �
LDesc  �������������������������ܱ�����������
Replaces fsxinfo.zip
From 21:2/100
To 21:2/115
Origin 21:1/1
Size 12
Crc AF083B2D
Path 21:1/1 1591287303 Thu Jun 04 16:15:03 2020 UTC htick/w32-mvcdll 1.9.0-cur 17-08-15
Seenby 21:1/1
Seenby 21:1/2
Pw WELCOME
Path 21:1/100 1591287395 Thu Jun 04 16:16:35 2020 UTC Mystic/1.12 A46
Seenby 21:1/100
Seenby 21:1/101
Seenby 21:1/151
Path 21:2/100 1591287460 Thu Jun 04 16:17:40 2020 UTC Mystic/1.12 A46
  )";

  const auto file = helper.CreateTempFile("fsxinfo.tic", kFSXINFO);
  const auto arc_path = wwiv::core::FilePath(helper.TempDir(), "fsxinfo.zip");
  {
    File af(arc_path);
    ASSERT_TRUE(af.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite));
    ASSERT_EQ(12, af.Write("hello world\n"));
    af.Close();
  }

  wwiv::sdk::files::TicParser p(file.parent_path());
  auto o = p.parse("fsxinfo.tic");
  ASSERT_TRUE(o);

  auto t = o.value();
  EXPECT_EQ(t.area, "fsx_info");
  EXPECT_EQ(18u, t.ldesc.size());
  EXPECT_EQ("Weekly infopack for fsxNet", t.desc);
  EXPECT_EQ("fsxinfo.zip", t.file);
  EXPECT_EQ("fsxinfo.zip", t.replaces);
  EXPECT_TRUE(t.exists());
  EXPECT_TRUE(t.crc_valid());
  EXPECT_TRUE(t.size_valid());
  EXPECT_TRUE(t.IsValid());
}


TEST(TicTest, Malformed_Addresses) {
  wwiv::core::test::FileHelper helper;

  const std::string kFSXINFO = R"(
Created by PXTIC/Win v7.0 (c) 2018 Santronics
Area [HNET] INFO
Origin Me, 954:895/1
From Me, 954:895/1
To Morgul, 954:895/5
File HOBBYNET.ZIP
  )";

  const auto file = helper.CreateTempFile("HOBBYNET.tic", kFSXINFO);

  wwiv::sdk::files::TicParser p(file.parent_path());
  auto o = p.parse("HOBBYNET.tic");
  ASSERT_TRUE(o);

  const auto& t = o.value();
  EXPECT_EQ("954:895/5", t.to.as_string(false, false));
  EXPECT_EQ("954:895/1", t.origin.as_string(false, false));
  EXPECT_EQ("954:895/1", t.from.as_string(false, false));
}

TEST(TicTest, FindFileAreaForTic) {
  wwiv::core::test::FileHelper helper;

  const std::string contents = R"(
Area AREANAME
Size 12
Crc AF083B2D
File sample.zip
)";
  const auto tic_path = helper.CreateTempFile("sample.tic", contents);
  const auto arc_path = wwiv::core::FilePath(helper.TempDir(), "sample.zip");
  {
    File af(arc_path);
    ASSERT_TRUE(af.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite));
    ASSERT_EQ(12, af.Write("hello world\n"));
    af.Close();
  }

  const auto data = helper.Dir("data");
  std::random_device rd{};
  wwiv::core::uuid_generator generator(rd);
  auto uuid = generator.generate();

  Network net{};
  net.name = "foo";
  net.uuid = uuid;

  wwiv::sdk::files::dir_area_t dt;
  dt.net_uuid = uuid;
  dt.area_tag = "AREANAME";
  wwiv::sdk::files::directory_t dir;
  dir.area_tags.emplace_back(dt);
  dir.name = "d1";

  wwiv::sdk::files::Dirs dirs(data, 0);
  dirs.set_dirs({dir});

  wwiv::sdk::files::TicParser p(tic_path.parent_path());
  auto ot = p.parse("sample.tic");
  ASSERT_TRUE(ot);
  auto tic = ot.value();

  auto o = wwiv::sdk::files::FindFileAreaForTic(dirs, tic, net);
  ASSERT_TRUE(o.has_value());
  auto area = o.value();
  EXPECT_EQ(dir.name, "d1");
}

TEST(TicTest, FindFileAreaForTic_NotFound) {
  wwiv::core::test::FileHelper helper;

  const std::string contents = R"(
Area AREANAME
Size 12
Crc AF083B2D
File sample.zip
)";
  const auto tic_path = helper.CreateTempFile("sample.tic", contents);
  const auto arc_path = wwiv::core::FilePath(helper.TempDir(), "sample.zip");
  {
    File af(arc_path);
    ASSERT_TRUE(af.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite));
    ASSERT_EQ(12, af.Write("hello world\n"));
    af.Close();
  }

  const auto data = helper.Dir("data");
  std::random_device rd{};
  wwiv::core::uuid_generator generator(rd);
  auto uuid = generator.generate();

  Network net{};
  net.name = "foo";
  net.uuid = uuid;

  wwiv::sdk::files::dir_area_t dt;
  dt.net_uuid = uuid;
  dt.area_tag = "2REANAME";
  wwiv::sdk::files::directory_t dir;
  dir.area_tags.emplace_back(dt);
  dir.name = "d1";

  wwiv::sdk::files::Dirs dirs(data, 0);
  dirs.set_dirs({dir});

  wwiv::sdk::files::TicParser p(tic_path.parent_path());
  auto ot = p.parse("sample.tic");
  ASSERT_TRUE(ot);
  auto tic = ot.value();

  auto o = wwiv::sdk::files::FindFileAreaForTic(dirs, tic, net);
  ASSERT_FALSE(o.has_value());
}

TEST(TicTest, IsValidTicFileName) {
  using wwiv::sdk::files::IsValidTicFileName;
  EXPECT_TRUE(IsValidTicFileName("sample.zip"));
  EXPECT_TRUE(IsValidTicFileName("WEATHER.ZIP"));
  EXPECT_TRUE(IsValidTicFileName("NODELIST.Z52"));
  EXPECT_TRUE(IsValidTicFileName(".hidden"));
  EXPECT_FALSE(IsValidTicFileName(""));
  EXPECT_FALSE(IsValidTicFileName("."));
  EXPECT_FALSE(IsValidTicFileName(".."));
  EXPECT_FALSE(IsValidTicFileName("../foo"));
  EXPECT_FALSE(IsValidTicFileName("../../etc/passwd"));
  EXPECT_FALSE(IsValidTicFileName("/etc/passwd"));
  EXPECT_FALSE(IsValidTicFileName("a/b"));
  EXPECT_FALSE(IsValidTicFileName("a\\b"));
  EXPECT_FALSE(IsValidTicFileName("..\\foo"));
  EXPECT_FALSE(IsValidTicFileName("C:foo.zip"));
  EXPECT_FALSE(IsValidTicFileName(std::string("foo\0bar", 7)));
}

// Creates "hello world\n" (12 bytes, CRC AF083B2D) at path.
static void WriteHelloWorld(const std::filesystem::path& path) {
  File f(path);
  ASSERT_TRUE(f.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite));
  ASSERT_EQ(12, f.Write("hello world\n"));
  f.Close();
}

TEST(TicTest, IsValid_ValidTic) {
  wwiv::core::test::FileHelper helper;
  ASSERT_TRUE(helper.Mkdir("ticdir"));
  const auto ticdir = helper.Dir("ticdir");
  WriteHelloWorld(wwiv::core::FilePath(ticdir, "sample.zip"));
  helper.CreateTempFile("ticdir/sample.tic", R"(
Area AREANAME
Size 12
Crc AF083B2D
File sample.zip
)");

  wwiv::sdk::files::TicParser p(ticdir);
  auto ot = p.parse("sample.tic");
  ASSERT_TRUE(ot);
  EXPECT_TRUE(ot.value().IsValid());
}

TEST(TicTest, IsValid_RejectsInvalidFileNames) {
  wwiv::core::test::FileHelper helper;
  ASSERT_TRUE(helper.Mkdir("ticdir"));
  const auto ticdir = helper.Dir("ticdir");
  ASSERT_TRUE(helper.Mkdir("ticdir/sub"));
  const auto subdir = helper.Dir("ticdir/sub");
  // Files that a crafted TIC name would reach, each matching the TIC's size and CRC.
  WriteHelloWorld(wwiv::core::FilePath(helper.TempDir(), "secret.txt"));
  WriteHelloWorld(wwiv::core::FilePath(subdir, "file.zip"));

  const std::vector<std::string> bad_names = {"../secret.txt", "sub/file.zip", ""};
  for (const auto& name : bad_names) {
    const auto contents = "Area AREANAME\nSize 12\nCrc AF083B2D\nFile " + name + "\n";
    helper.CreateTempFile("ticdir/bad.tic", contents);
    wwiv::sdk::files::TicParser p(ticdir);
    auto ot = p.parse("bad.tic");
    ASSERT_TRUE(ot) << name;
    const auto& t = ot.value();
    EXPECT_EQ(name, t.file);
    EXPECT_FALSE(t.IsValid()) << "name: '" << name << "'";
  }

  // Confirm the traversed files really exist and match, so the rejection comes
  // from the file name check and not from a missing or mismatched file.
  wwiv::sdk::files::TicParser p(ticdir);
  helper.CreateTempFile("ticdir/bad.tic", "Area AREANAME\nSize 12\nCrc AF083B2D\nFile ../secret.txt\n");
  auto ot = p.parse("bad.tic");
  ASSERT_TRUE(ot);
  auto t = ot.value();
  ASSERT_TRUE(t.exists());
  ASSERT_TRUE(t.crc_valid());
  ASSERT_TRUE(t.size_valid());
  EXPECT_FALSE(t.IsValid());
}

namespace {
std::optional<wwiv::sdk::files::Tic> ParseTicLines(const std::vector<std::string>& lines) {
  wwiv::sdk::files::TicParser p(".");
  return p.parse("sample.tic", lines);
}
} // namespace

TEST(TicTest, MultipleDescLines) {
  const auto o = ParseTicLines({
      "Area DOORS",
      "File SAMPLE.ZIP",
      "Desc Sample door for WWIV",
      "Desc Free - no key, no ads, no tracking.",
      "Desc Supports FOSSIL drivers",
  });
  ASSERT_TRUE(o);
  const auto& t = o.value();
  EXPECT_EQ("Sample door for WWIV", t.desc);
  ASSERT_EQ(2u, t.ldesc.size());
  EXPECT_EQ("Free - no key, no ads, no tracking.", t.ldesc.at(0));
  EXPECT_EQ("Supports FOSSIL drivers", t.ldesc.at(1));
}

TEST(TicTest, MultipleDescLines_BlankContinuationKept) {
  const auto o = ParseTicLines({
      "File SAMPLE.ZIP",
      "Desc Sample door for WWIV",
      "Desc",
      "Desc Second paragraph",
  });
  ASSERT_TRUE(o);
  const auto& t = o.value();
  EXPECT_EQ("Sample door for WWIV", t.desc);
  ASSERT_EQ(2u, t.ldesc.size());
  EXPECT_EQ("", t.ldesc.at(0));
  EXPECT_EQ("Second paragraph", t.ldesc.at(1));
}

TEST(TicTest, SingleDescWithLdesc) {
  const auto o = ParseTicLines({
      "File SAMPLE.ZIP",
      "Desc Weekly infopack",
      "LDesc Line one",
      "LDesc Line two",
  });
  ASSERT_TRUE(o);
  const auto& t = o.value();
  EXPECT_EQ("Weekly infopack", t.desc);
  ASSERT_EQ(2u, t.ldesc.size());
  EXPECT_EQ("Line one", t.ldesc.at(0));
  EXPECT_EQ("Line two", t.ldesc.at(1));
}

TEST(TicTest, MultipleDescLinesWithLdesc) {
  const auto o = ParseTicLines({
      "File SAMPLE.ZIP",
      "Desc Title line",
      "Desc Continued line",
      "LDesc Long line one",
      "LDesc Long line two",
  });
  ASSERT_TRUE(o);
  const auto& t = o.value();
  EXPECT_EQ("Title line", t.desc);
  ASSERT_EQ(3u, t.ldesc.size());
  EXPECT_EQ("Continued line", t.ldesc.at(0));
  EXPECT_EQ("Long line one", t.ldesc.at(1));
  EXPECT_EQ("Long line two", t.ldesc.at(2));
}

TEST(TicTest, LeadingEmptyDescLine) {
  const auto o = ParseTicLines({
      "File SAMPLE.ZIP",
      "Desc",
      "Desc Real title",
      "Desc Second line",
  });
  ASSERT_TRUE(o);
  const auto& t = o.value();
  EXPECT_EQ("Real title", t.desc);
  ASSERT_EQ(1u, t.ldesc.size());
  EXPECT_EQ("Second line", t.ldesc.at(0));
}

TEST(TicTest, LdescOnlyUsesFirstNonEmptyLdesc) {
  const auto o = ParseTicLines({
      "File SAMPLE.ZIP",
      "LDesc",
      "LDesc First real line",
      "LDesc Second line",
  });
  ASSERT_TRUE(o);
  const auto& t = o.value();
  EXPECT_EQ("First real line", t.desc);
  ASSERT_EQ(3u, t.ldesc.size());
  EXPECT_EQ("", t.ldesc.at(0));
  EXPECT_EQ("First real line", t.ldesc.at(1));
  EXPECT_EQ("Second line", t.ldesc.at(2));
}

TEST(TicTest, EmptyDescWithLdescUsesLdesc) {
  const auto o = ParseTicLines({
      "File SAMPLE.ZIP",
      "Desc",
      "LDesc Long description title",
  });
  ASSERT_TRUE(o);
  const auto& t = o.value();
  EXPECT_EQ("Long description title", t.desc);
  ASSERT_EQ(1u, t.ldesc.size());
}

TEST(TicTest, NoDescriptionAtAll) {
  const auto o = ParseTicLines({
      "File SAMPLE.ZIP",
      "Area DOORS",
  });
  ASSERT_TRUE(o);
  const auto& t = o.value();
  EXPECT_TRUE(t.desc.empty());
  EXPECT_TRUE(t.ldesc.empty());
}
