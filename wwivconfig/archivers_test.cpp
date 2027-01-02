/**************************************************************************/
/*                                                                        */
/*                  WWIV Initialization Utility Version 5                 */
/*             Copyright (C)1998-2022, WWIV Software Services             */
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
#include "wwivconfig/archivers.h"

#include "core/file.h"
#include "core/os.h"
#include "core/test/file_helper.h"
#include "local_io/wconstants.h"
#include "sdk/filenames.h"
#include "sdk/files/arc.h"
#include "gtest/gtest.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

// Read a fixed-size field without going past its end.
template <size_t N> std::string field(const char (&f)[N]) { return std::string(f, strnlen(f, N)); }

std::vector<std::string> commands(const arcrec& a) {
  return {field(a.arca), field(a.arce), field(a.arcl), field(a.arcd), field(a.arck), field(a.arct)};
}

std::string program(const std::string& command) { return command.substr(0, command.find(' ')); }

void expect_record(const arcrec& actual, const arcrec& expected) {
  EXPECT_EQ(field(actual.name), field(expected.name));
  EXPECT_EQ(field(actual.extension), field(expected.extension));
  EXPECT_EQ(commands(actual), commands(expected));
}

template <size_t N> void expect_terminated(const char (&f)[N], const std::string& context) {
  EXPECT_NE(std::memchr(f, '\0', N), nullptr) << context;
}

// A temporary directory stands in for PATH; the process PATH is never changed.
std::string make_archiver_path(const wwiv::core::test::FileHelper& helper,
                               const std::string& dirname, bool windows,
                               const std::vector<std::string>& programs) {
  EXPECT_TRUE(helper.Mkdir(dirname));
  const std::filesystem::path dir = helper.TempDir() / dirname;
  for (auto p : programs) {
    if (windows && p != "zip" && p != "unzip") {
      p += ".exe";
    }
#ifdef _WIN32
    // Windows finds bare program names only with an executable extension.
    if (!p.ends_with(".exe")) {
      p += ".exe";
    }
#endif
    const auto file = dir / p;
    {
      std::ofstream f(file);
      f << "#!/bin/sh\n";
    }
#ifndef _WIN32
    std::filesystem::permissions(file, std::filesystem::perms::owner_all |
                                           std::filesystem::perms::group_read |
                                           std::filesystem::perms::group_exec);
#endif
  }
  return dir.string();
}

void expect_tables(const std::vector<arcrec>& actual, const std::vector<arcrec>& expected) {
  ASSERT_EQ(actual.size(), expected.size());
  ASSERT_EQ(static_cast<int>(actual.size()), MAX_ARCS);
  for (size_t i = 0; i < actual.size(); i++) {
    SCOPED_TRACE(i);
    expect_record(actual[i], expected[i]);
  }
}

} // namespace

TEST(DefaultArchiversTest, BothPlatformsKeepOrderAndFillAllSlots) {
  const std::vector<std::string> names{"Zip", "Arj", "Rar", "Lzh", "Pak", "Arc", "7z"};
  const std::vector<std::string> extensions{"ZIP", "ARJ", "RAR", "LZH", "PAK", "ARC", "7Z"};
  for (const bool windows : {false, true}) {
    SCOPED_TRACE(windows ? "Windows" : "Unix");
    const auto arcs = default_archivers(windows);
    ASSERT_EQ(static_cast<int>(arcs.size()), MAX_ARCS);
    ASSERT_GE(arcs.size(), names.size());
    for (size_t i = 0; i < names.size(); i++) {
      EXPECT_EQ(field(arcs[i].name), names[i]);
      EXPECT_EQ(field(arcs[i].extension), extensions[i]);
    }
    for (size_t i = names.size(); i < arcs.size(); i++) {
      EXPECT_EQ(field(arcs[i].name), "New Archiver Name");
      EXPECT_EQ(field(arcs[i].extension), "EXT");
    }
  }
}

TEST(DefaultArchiversTest, EveryFieldIsTerminatedAndFitsTheEditor) {
  wwiv::core::test::FileHelper helper;
  for (const bool windows : {false, true}) {
    auto tables = default_archivers(windows);
    const auto path = make_archiver_path(helper, windows ? "winlen" : "unixlen", windows, {"7z"});
    const auto fallback = default_archivers_for_path(windows, std::string_view(path));
    ASSERT_EQ(static_cast<int>(fallback.size()), MAX_ARCS);
    EXPECT_EQ("7z", program(fallback[0].arce).substr(0, 2));
    for (const auto& a : fallback) {
      tables.push_back(a);
    }
    for (const auto& a : tables) {
      const auto name = field(a.name);
      expect_terminated(a.name, name);
      expect_terminated(a.extension, name);
      expect_terminated(a.arca, name);
      expect_terminated(a.arce, name);
      expect_terminated(a.arcl, name);
      expect_terminated(a.arcd, name);
      expect_terminated(a.arck, name);
      expect_terminated(a.arct, name);
      EXPECT_LE(field(a.name).size(), 31u);
      EXPECT_LE(field(a.extension).size(), 3u);
      for (const auto& c : commands(a)) {
        EXPECT_LE(c.size(), 49u) << name << ": " << c;
      }
    }
  }
}

TEST(DefaultArchiversTest, ExtractionIsQuietAndDoesNotPrompt) {
  for (const bool windows : {false, true}) {
    SCOPED_TRACE(windows ? "Windows" : "Unix");
    const auto arcs = default_archivers(windows);
    ASSERT_EQ(static_cast<int>(arcs.size()), MAX_ARCS);
    const std::vector<std::vector<std::string>> flags{
        {"-qq", "-o", "-j", "-C", "-P", "\"\""},
        {"-y"},
        {"-inul", "-o+", "-p-", "-y"},
        {windows ? "eo" : "eifq"},
        {"-e"},
        {"-e"},
        {"-y", "-bd", "-p\"\""},
    };
    for (size_t i = 0; i < flags.size(); i++) {
      const auto command = field(arcs[i].arce);
      const auto words = " " + command + " ";
      EXPECT_NE(command.find("\"%1\""), std::string::npos) << command;
      EXPECT_NE(command.find("%2"), std::string::npos) << command;
      for (const auto& flag : flags[i]) {
        EXPECT_NE(words.find(" " + flag + " "), std::string::npos)
            << command << " missing " << flag;
      }
    }
  }
}

TEST(DefaultArchiversTest, UnixUsesNativeProgramsAndQuotedArchiveNames) {
  const auto arcs = default_archivers(false);
  ASSERT_EQ(static_cast<int>(arcs.size()), MAX_ARCS);
  for (size_t i : {0u, 1u, 2u, 3u, 6u}) {
    for (const auto& c : commands(arcs[i])) {
      if (c.empty() || c == "@internal") {
        continue;
      }
      EXPECT_EQ(program(c).find(".exe"), std::string::npos) << c;
      EXPECT_NE(c.find("\"%1\""), std::string::npos) << c;
    }
  }
  for (const auto& c : {arcs[2].arce, arcs[2].arcl, arcs[2].arct}) {
    EXPECT_EQ("unrar", program(c));
  }
  EXPECT_EQ("rar", program(arcs[2].arca));
}

TEST(DefaultArchiversTest, WindowsKeepsExecutableNamesAndLegacyArchiversRemain) {
  const auto win = default_archivers(true);
  const auto unix_arcs = default_archivers(false);
  ASSERT_EQ(static_cast<int>(win.size()), MAX_ARCS);
  ASSERT_EQ(static_cast<int>(unix_arcs.size()), MAX_ARCS);
  for (size_t i : {1u, 2u, 3u, 6u}) {
    for (const auto& c : commands(win[i])) {
      if (c.empty() || c == "@internal") {
        continue;
      }
      const auto p = program(c);
      ASSERT_GE(p.size(), 4u);
      EXPECT_EQ(".exe", p.substr(p.size() - 4)) << c;
    }
  }
  for (size_t i : {4u, 5u}) {
    expect_record(unix_arcs[i], win[i]);
    EXPECT_EQ("pkpak.exe -a \"%1\" %2", field(win[i].arca));
    EXPECT_EQ("pkunpak.exe -e  \"%1\" %2", field(win[i].arce));
  }
  for (const auto* arcs : {&win, &unix_arcs}) {
    const auto& rar = (*arcs)[2];
    for (const auto& c : commands(rar)) {
      EXPECT_EQ(c.find("-std"), std::string::npos) << c;
    }
    EXPECT_NE(field(rar.arcd).find(" @BBSADS.TXT"), std::string::npos);
    EXPECT_NE(field(rar.arck).find(" c -p- -y -zCOMMENT.TXT "), std::string::npos);
  }
}

TEST(DefaultArchiversTest, CommandsMatchBothPlatformsWithoutTruncation) {
  struct Expected {
    bool windows;
    size_t index;
    std::vector<std::string> commands;
  };
  const std::vector<Expected> expected{
      {false,
       0,
       {"zip -j \"%1\" %2", "unzip -qq -o -j -C -P \"\" \"%1\" %2", "@internal",
        "zip -d \"%1\" -@ < BBSADS.TXT", "zip -z \"%1\" < COMMENT.TXT", "unzip -t -P \"\" \"%1\""}},
      {false,
       1,
       {"arj a \"%1\" %2", "arj e -y \"%1\" %2", "@internal", "arj d \"%1\" !BBSADS.TXT",
        "arj c \"%1\" -zCOMMENT.TXT", "arj t \"%1\""}},
      {false,
       2,
       {"rar a -s- \"%1\" %2", "unrar e -inul -o+ -p- -y \"%1\" %2", "unrar l -p- \"%1\"",
        "rar d -p- -y \"%1\" @BBSADS.TXT", "rar c -p- -y -zCOMMENT.TXT \"%1\"",
        "unrar t -p- -y \"%1\""}},
      {false,
       3,
       {"lha a \"%1\" %2", "lha eifq \"%1\" %2", "@internal", "lha d \"%1\" < BBSADS.TXT", "",
        "lha t \"%1\""}},
      {false,
       4,
       {"pkpak.exe -a \"%1\" %2", "pkunpak.exe -e  \"%1\" %2", "@internal",
        "pkpak.exe -d \"%1\"  @BBSADS.TXT", "pkpak.exe -c \"%1\" < COMMENT.TXT ",
        "pkunpak.exe -t \"%1\""}},
      {false,
       5,
       {"pkpak.exe -a \"%1\" %2", "pkunpak.exe -e  \"%1\" %2", "@internal",
        "pkpak.exe -d \"%1\"  @BBSADS.TXT", "pkpak.exe -c \"%1\" < COMMENT.TXT ",
        "pkunpak.exe -t \"%1\""}},
      {false,
       6,
       {"7z a \"%1\" %2", "7z e -y -bd -ssc- -p\"\" \"%1\" %2", "7z l -p\"\" \"%1\"",
        "7z d -y -bd \"%1\" @BBSADS.TXT", "", "7z t -y -bd -p\"\" \"%1\""}},
      {true,
       0,
       {"zip -j \"%1\" %2", "unzip -qq -o -j -C -P \"\" \"%1\" %2", "@internal",
        "zip -d \"%1\" -@ < BBSADS.TXT", "zip -z \"%1\" < COMMENT.TXT", "unzip -t -P \"\" \"%1\""}},
      {true,
       1,
       {"arj.exe a \"%1\" %2", "arj.exe e -y \"%1\" %2", "@internal",
        "arj.exe d \"%1\" !BBSADS.TXT", "arj.exe c \"%1\" -zCOMMENT.TXT", "arj.exe t \"%1\""}},
      {true,
       2,
       {"rar.exe a -s- \"%1\" %2", "rar.exe e -inul -o+ -p- -y \"%1\" %2", "rar.exe l -p- \"%1\"",
        "rar.exe d -p- -y \"%1\" @BBSADS.TXT", "rar.exe c -p- -y -zCOMMENT.TXT \"%1\"",
        "rar.exe t -p- -y \"%1\""}},
      {true,
       3,
       {"lha.exe a \"%1\" %2", "lha.exe eo  \"%1\" %2", "@internal",
        "lha.exe d \"%1\"  < BBSADS.TXT", "", "lha.exe t \"%1\""}},
      {true,
       6,
       {"7z.exe a \"%1\" %2", "7z.exe e -y -bd -p\"\" \"%1\" %2", "7z.exe l -p\"\" \"%1\"",
        "7z.exe d -y -bd \"%1\" @BBSADS.TXT", "", "7z.exe t -y -bd -p\"\" \"%1\""}},
  };
  for (const auto& e : expected) {
    const auto arcs = default_archivers(e.windows);
    ASSERT_LT(e.index, arcs.size());
    EXPECT_EQ(e.commands, commands(arcs[e.index]))
        << (e.windows ? "Windows" : "Unix") << " archiver " << e.index;
  }
}

TEST(DefaultArchiversTest, TestingAndListingDoNotPromptForPasswords) {
  for (const bool windows : {false, true}) {
    SCOPED_TRACE(windows ? "Windows" : "Unix");
    const auto arcs = default_archivers(windows);
    ASSERT_EQ(static_cast<int>(arcs.size()), MAX_ARCS);

    EXPECT_STREQ("@internal", arcs[0].arcl);
    EXPECT_STREQ("unzip -t -P \"\" \"%1\"", arcs[0].arct);
    if (windows) {
      EXPECT_STREQ("rar.exe l -p- \"%1\"", arcs[2].arcl);
      EXPECT_STREQ("rar.exe t -p- -y \"%1\"", arcs[2].arct);
      EXPECT_STREQ("7z.exe l -p\"\" \"%1\"", arcs[6].arcl);
      EXPECT_STREQ("7z.exe t -y -bd -p\"\" \"%1\"", arcs[6].arct);
    } else {
      EXPECT_STREQ("unrar l -p- \"%1\"", arcs[2].arcl);
      EXPECT_STREQ("unrar t -p- -y \"%1\"", arcs[2].arct);
      EXPECT_STREQ("7z l -p\"\" \"%1\"", arcs[6].arcl);
      EXPECT_STREQ("7z t -y -bd -p\"\" \"%1\"", arcs[6].arct);
    }
    // -inul would hide the listing itself.
    EXPECT_EQ(field(arcs[2].arcl).find("-inul"), std::string::npos);
  }
}

TEST(DefaultArchiversTest, SevenZipOnlyReplacesMissingNativeCommands) {
  wwiv::core::test::FileHelper helper;
  const auto saved_path = wwiv::os::environment_variable("PATH");
  for (const bool windows : {false, true}) {
    SCOPED_TRACE(windows ? "Windows" : "Unix");
    const auto path = make_archiver_path(helper, windows ? "win7" : "unix7", windows, {"7z"});
    const auto arcs = default_archivers_for_path(windows, std::string_view(path));
    const auto native = default_archivers(windows);
    ASSERT_EQ(static_cast<int>(arcs.size()), MAX_ARCS);

    const std::string p = windows ? "7z.exe " : "7z ";
    const std::string extract = p + (windows ? R"(e -y -bd -p"" "%1" %2)"
                                             : R"(e -y -bd -ssc- -p"" "%1" %2)");
    const std::vector<std::string> zip{
        p + R"(a -tzip "%1" %2)",
        extract,
        "@internal",
        p + R"(d -y -bd "%1" @BBSADS.TXT)",
        "",
        p + R"(t -y -bd -p"" "%1")",
    };
    EXPECT_EQ(zip, commands(arcs[0]));
    for (size_t i : {1u, 2u, 3u}) {
      SCOPED_TRACE(i);
      EXPECT_STREQ(native[i].arca, arcs[i].arca);
      EXPECT_EQ(extract, field(arcs[i].arce));
      EXPECT_STREQ(native[i].arcd, arcs[i].arcd);
      EXPECT_STREQ(native[i].arck, arcs[i].arck);
      EXPECT_EQ(p + R"(t -y -bd -p"" "%1")", field(arcs[i].arct));
      if (i == 2) {
        EXPECT_EQ(p + R"(l -p"" "%1")", field(arcs[i].arcl));
      } else {
        EXPECT_STREQ("@internal", arcs[i].arcl);
      }
    }
    for (size_t i = 4; i < arcs.size(); i++) {
      expect_record(arcs[i], native[i]);
    }
  }
  EXPECT_EQ(saved_path, wwiv::os::environment_variable("PATH"));
}

TEST(DefaultArchiversTest, ZipAndUnzipFallbacksAreIndependent) {
  wwiv::core::test::FileHelper helper;
  for (const bool windows : {false, true}) {
    SCOPED_TRACE(windows ? "Windows" : "Unix");
    const auto native = default_archivers(windows);
    const std::string p = windows ? "7z.exe " : "7z ";
    const std::string extract = p + (windows ? R"(e -y -bd -p"" "%1" %2)"
                                             : R"(e -y -bd -ssc- -p"" "%1" %2)");
    const auto add_path =
        make_archiver_path(helper, windows ? "winzip" : "unixzip", windows, {"zip", "7z"});
    const auto add = default_archivers_for_path(windows, std::string_view(add_path));
    ASSERT_EQ(static_cast<int>(add.size()), MAX_ARCS);
    EXPECT_STREQ(native[0].arca, add[0].arca);
    EXPECT_STREQ(native[0].arcd, add[0].arcd);
    EXPECT_STREQ(native[0].arck, add[0].arck);
    EXPECT_STREQ("@internal", add[0].arcl);
    EXPECT_EQ(extract, field(add[0].arce));
    EXPECT_EQ(p + R"(t -y -bd -p"" "%1")", field(add[0].arct));

    const auto read_path =
        make_archiver_path(helper, windows ? "winunzip" : "unixunzip", windows, {"unzip", "7z"});
    const auto read = default_archivers_for_path(windows, std::string_view(read_path));
    ASSERT_EQ(static_cast<int>(read.size()), MAX_ARCS);
    EXPECT_STREQ(native[0].arce, read[0].arce);
    EXPECT_STREQ(native[0].arct, read[0].arct);
    EXPECT_STREQ("@internal", read[0].arcl);
    EXPECT_EQ(p + R"(a -tzip "%1" %2)", field(read[0].arca));
    EXPECT_EQ(p + R"(d -y -bd "%1" @BBSADS.TXT)", field(read[0].arcd));
    EXPECT_STREQ("", read[0].arck);
  }
}

TEST(DefaultArchiversTest, RarFallbackChecksThePlatformReader) {
  wwiv::core::test::FileHelper helper;
  const auto unix_rar = make_archiver_path(helper, "unixrar", false, {"rar", "7z"});
  const auto unix_arcs = default_archivers_for_path(false, std::string_view(unix_rar));
  ASSERT_EQ(static_cast<int>(unix_arcs.size()), MAX_ARCS);
  EXPECT_STREQ("7z e -y -bd -ssc- -p\"\" \"%1\" %2", unix_arcs[2].arce);

  const auto unix_unrar = make_archiver_path(helper, "unixunrar", false, {"unrar", "7z"});
  const auto unix_reader = default_archivers_for_path(false, std::string_view(unix_unrar));
  ASSERT_EQ(static_cast<int>(unix_reader.size()), MAX_ARCS);
  expect_record(unix_reader[2], default_archivers(false)[2]);

  const auto win_unrar = make_archiver_path(helper, "winunrar", true, {"unrar", "7z"});
  const auto win_arcs = default_archivers_for_path(true, std::string_view(win_unrar));
  ASSERT_EQ(static_cast<int>(win_arcs.size()), MAX_ARCS);
  EXPECT_STREQ("7z.exe e -y -bd -p\"\" \"%1\" %2", win_arcs[2].arce);
}

TEST(DefaultArchiversTest, InstalledNativeToolsArePreferredOverSevenZip) {
  wwiv::core::test::FileHelper helper;
  for (const bool windows : {false, true}) {
    SCOPED_TRACE(windows ? "Windows" : "Unix");
    const auto path =
        make_archiver_path(helper, windows ? "winall" : "unixall", windows,
                           {"zip", "unzip", "arj", windows ? "rar" : "unrar", "lha", "7z"});
    expect_tables(default_archivers_for_path(windows, std::string_view(path)),
                  default_archivers(windows));
  }
}

TEST(DefaultArchiversTest, NoSevenZipPreservesNativeDefaults) {
  wwiv::core::test::FileHelper helper;
  for (const bool windows : {false, true}) {
    SCOPED_TRACE(windows ? "Windows" : "Unix");
    const auto path = make_archiver_path(helper, windows ? "winnone" : "unixnone", windows, {});
    expect_tables(default_archivers_for_path(windows, std::string_view(path)),
                  default_archivers(windows));
    expect_tables(default_archivers_for_path(windows, std::string_view("")),
                  default_archivers(windows));
  }
}

TEST(DefaultArchiversTest, CreateArcsWritesCompleteDefaultFile) {
  wwiv::core::test::FileHelper helper;
  ASSERT_TRUE(create_arcs(nullptr, helper.TempDir()));
  const auto path = std::filesystem::path(wwiv::core::FilePath(helper.TempDir(), ARCHIVER_DAT));
  EXPECT_EQ(std::filesystem::file_size(path), MAX_ARCS * sizeof(arcrec));

  std::vector<arcrec> written(MAX_ARCS);
  {
    std::ifstream f(path, std::ios::binary);
    ASSERT_TRUE(f.is_open());
    f.read(reinterpret_cast<char*>(written.data()),
           static_cast<std::streamsize>(written.size() * sizeof(arcrec)));
    ASSERT_TRUE(f.good());
  }
#ifdef _WIN32
  constexpr bool windows = true;
#else
  constexpr bool windows = false;
#endif
  const auto expected = default_archivers(windows);
  const auto seven_path = make_archiver_path(helper, "written-seven", windows, {"7z"});
  const auto fallback = default_archivers_for_path(windows, std::string_view(seven_path));
  ASSERT_EQ(static_cast<int>(written.size()), MAX_ARCS);
  ASSERT_EQ(expected.size(), written.size());
  ASSERT_EQ(fallback.size(), written.size());
  const std::vector<std::string> extensions{"ZIP", "ARJ", "RAR", "LZH", "PAK", "ARC", "7Z"};
  for (size_t i = 0; i < extensions.size(); i++) {
    EXPECT_EQ(extensions[i], field(written[i].extension));
  }
  EXPECT_EQ("7z", field(written[6].name));
  EXPECT_STREQ("@internal", written[0].arcl);
  for (size_t i = 0; i < written.size(); i++) {
    EXPECT_EQ(field(expected[i].name), field(written[i].name));
    EXPECT_EQ(field(expected[i].extension), field(written[i].extension));
    // The host PATH determines the choice; each written command must be either
    // the native default or the 7z fallback.
    const auto actual = commands(written[i]);
    const auto native = commands(expected[i]);
    const auto seven = commands(fallback[i]);
    for (size_t j = 0; j < actual.size(); j++) {
      EXPECT_TRUE(actual[j] == native[j] || actual[j] == seven[j])
          << "archiver " << i << ", command " << j << ": " << actual[j];
    }
  }

  // WWIV identifies archives by their contents, so the 7z entry needs signature detection.
  const std::string seven_zip("\x37\x7a\xbc\xaf\x27\x1c\x00\x04\x00\x00\x00\x00", 12);
  std::filesystem::path archive;
  {
    std::ofstream f(helper.TempDir() / "test.7z", std::ios::binary);
    f.write(seven_zip.data(), static_cast<std::streamsize>(seven_zip.size()));
    archive = helper.TempDir() / "test.7z";
  }
  const auto detected = wwiv::sdk::files::find_arcrec(written, archive);
  ASSERT_TRUE(detected.has_value());
  EXPECT_EQ("7Z", field(detected->extension));

  std::string invalid = seven_zip;
  invalid[2] = 'X';
  {
    std::ofstream f(archive, std::ios::binary | std::ios::trunc);
    f.write(invalid.data(), static_cast<std::streamsize>(invalid.size()));
  }
  EXPECT_FALSE(wwiv::sdk::files::determine_arc_extension(archive).has_value());
}
