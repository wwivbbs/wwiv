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
#include "wwivconfig/archiver_check.h"

#include "core/file.h"
#include "core/os.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "gtest/gtest.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

using namespace wwiv::core;
using namespace wwiv::core::test;
using namespace wwiv::wwivconfig;

namespace {

#ifdef _WIN32
constexpr const char* kPathDelim = ";";
#else
constexpr const char* kPathDelim = ":";
#endif

arcrec make_arc(const char* ext, const char* arca, const char* arce) {
  arcrec a{};
  wwiv::strings::to_char_array(a.extension, ext);
  wwiv::strings::to_char_array(a.arca, arca);
  wwiv::strings::to_char_array(a.arce, arce);
  return a;
}

std::vector<arcrec> zip_arcs() {
  return {make_arc("ZIP", "zip -j \"%1\" %2", "unzip -o -j -C \"%1\" %2")};
}

// Creates temp directories used as PATH entries. PATH is never changed in the
// process environment; tests pass path_ to the functions under test.
class ArchiverCheckTest : public ::testing::Test {
protected:
  void SetUp() override {
    saved_path_ = wwiv::os::environment_variable("PATH");
    base_ = helper.TempDir();
    helper.Mkdir("bin");
    bindir_ = wwiv::core::FilePath(base_, "bin");
    helper.Mkdir("wwiv");
    wwivdir_ = wwiv::core::FilePath(base_, "wwiv");
    path_ = bindir_.string();
  }

  void TearDown() override {
    // The tests must not change the process-wide PATH.
    EXPECT_EQ(saved_path_, wwiv::os::environment_variable("PATH"));
  }

  std::filesystem::path MakeProgram(const std::filesystem::path& dir, const std::string& name) {
    const auto p = wwiv::core::FilePath(dir, name);
    std::ofstream f(p);
    f << "#!/bin/sh\n";
    f.close();
#ifndef _WIN32
    std::filesystem::permissions(p, std::filesystem::perms::owner_all |
                                        std::filesystem::perms::group_read |
                                        std::filesystem::perms::group_exec);
#endif
    return p;
  }

#ifdef _WIN32
  // Windows programs need an executable extension.
  static std::string ProgramName(const std::string& name) { return name + ".exe"; }
#else
  static std::string ProgramName(const std::string& name) { return name; }
#endif

  void ExpectLinesFit(const std::vector<std::string>& lines) {
    ASSERT_FALSE(lines.empty());
    for (const auto& l : lines) {
      EXPECT_LE(l.size(), 72u) << l;
    }
  }

  static bool Contains(const std::vector<std::string>& lines, const std::string& text) {
    for (const auto& l : lines) {
      if (l.find(text) != std::string::npos) {
        return true;
      }
    }
    return false;
  }

  FileHelper helper;
  std::string saved_path_;
  std::filesystem::path base_;
  std::filesystem::path bindir_;
  std::filesystem::path wwivdir_;
  std::string path_;
};

} // namespace

TEST(ArchiverProgramFromCommand, BareName) {
  EXPECT_EQ("zip", archiver_program_from_command("zip -j \"%1\" %2"));
  EXPECT_EQ("unzip", archiver_program_from_command("unzip -o -j -C \"%1\" %2"));
  EXPECT_EQ("unzip", archiver_program_from_command("  unzip -l %1"));
  EXPECT_EQ("zip.exe", archiver_program_from_command("zip.exe"));
  EXPECT_EQ("", archiver_program_from_command(""));
  EXPECT_EQ("", archiver_program_from_command("   "));
  EXPECT_EQ("", archiver_program_from_command("\"   \""));
}

TEST(ArchiverProgramFromCommand, QuotedPathWithSpaces) {
  EXPECT_EQ("C:\\Program Files\\7-Zip\\7z.exe",
            archiver_program_from_command("\"C:\\Program Files\\7-Zip\\7z.exe\" a \"%1\" %2"));
#ifdef _WIN32
  EXPECT_EQ("'/opt/my", archiver_program_from_command("'/opt/my tools/zip' %1"));
#else
  EXPECT_EQ("/opt/my tools/zip", archiver_program_from_command("'/opt/my tools/zip' %1"));
#endif
  EXPECT_EQ("C:\\Tools\\zip.exe", archiver_program_from_command("\"C:\\Tools\\zip.exe"));
}

TEST_F(ArchiverCheckTest, FoundOnPath) {
  MakeProgram(bindir_, ProgramName("zip"));
  EXPECT_TRUE(archiver_program_found("zip", path_));
  EXPECT_FALSE(archiver_program_found("unzip", path_));
  EXPECT_FALSE(archiver_program_found("", path_));
}

TEST_F(ArchiverCheckTest, InBbsDirButNotOnPathIsNotFound) {
  // networkf runs archivers after changing into a temp directory, so a copy in
  // the WWIV directory is not found unless that directory is on PATH.
  MakeProgram(wwivdir_, ProgramName("unzip"));
  EXPECT_FALSE(archiver_program_found("unzip", path_));

  EXPECT_TRUE(archiver_program_found("unzip", path_ + kPathDelim + wwivdir_.string()));
}

TEST_F(ArchiverCheckTest, RelativePathIsRejected) {
  // Even if the file exists relative to the WWIV directory or the current
  // directory, networkf runs from a temp directory, so a relative path fails.
  helper.Mkdir("wwiv/bin");
  const auto reldir = wwiv::core::FilePath(wwivdir_, "bin");
  MakeProgram(reldir, ProgramName("zip"));
  MakeProgram(wwivdir_, ProgramName("zip"));

  EXPECT_FALSE(archiver_program_found("bin/zip", path_));
  EXPECT_FALSE(archiver_program_found("./zip", path_));
  EXPECT_FALSE(archiver_program_found("wwiv/bin/zip", path_));
#ifdef _WIN32
  EXPECT_FALSE(archiver_program_found("bin\\zip", path_));
#endif
}

TEST_F(ArchiverCheckTest, RelativePathInCommandIsReportedMissing) {
  const auto arcs =
      std::vector<arcrec>{make_arc("ZIP", "bin/zip -j \"%1\" %2", "unzip -o -j -C \"%1\" %2")};
  helper.Mkdir("bin2");
  MakeProgram(bindir_, ProgramName("unzip"));

  const auto result = check_ftn_archivers("ZIP", arcs, path_);
  EXPECT_EQ((std::vector<std::string>{"bin/zip"}), result.missing_programs);
}

#ifndef _WIN32
TEST_F(ArchiverCheckTest, NotExecutableIsNotFound) {
  const auto p = wwiv::core::FilePath(bindir_, "zip");
  std::ofstream(p) << "not a program";
  std::filesystem::permissions(p, std::filesystem::perms::owner_read |
                                      std::filesystem::perms::owner_write);
  EXPECT_FALSE(archiver_program_found("zip", path_));
}

TEST_F(ArchiverCheckTest, DirectoryIsNotFound) {
  std::filesystem::create_directory(wwiv::core::FilePath(bindir_, "zip"));
  EXPECT_FALSE(archiver_program_found("zip", path_));
}
#else
TEST_F(ArchiverCheckTest, WindowsNeedsExecutableExtension) {
  // An extensionless file or a .txt file named like the program cannot run.
  MakeProgram(bindir_, "zip");
  MakeProgram(bindir_, "unzip.txt");
  EXPECT_FALSE(archiver_program_found("zip", path_));
  EXPECT_FALSE(archiver_program_found("unzip", path_));
  EXPECT_FALSE(archiver_program_found("unzip.txt", path_));

  MakeProgram(bindir_, "zip.exe");
  EXPECT_TRUE(archiver_program_found("zip", path_));
  EXPECT_TRUE(archiver_program_found("zip.exe", path_));
}
#endif

TEST_F(ArchiverCheckTest, FullPathInCommand) {
  const auto p = MakeProgram(wwivdir_, ProgramName("zip"));
  EXPECT_TRUE(archiver_program_found(p.string(), path_));
  EXPECT_FALSE(archiver_program_found(wwiv::core::FilePath(wwivdir_, "missing").string(), path_));
}

TEST_F(ArchiverCheckTest, MissingProgramsForZip) {
  const auto arcs = zip_arcs();

  auto result = check_ftn_archivers("ZIP", arcs, path_);
  EXPECT_TRUE(result.archiver_configured);
  EXPECT_EQ((std::vector<std::string>{"zip", "unzip"}), result.missing_programs);

  MakeProgram(bindir_, ProgramName("zip"));
  result = check_ftn_archivers("zip", arcs, path_);
  EXPECT_EQ((std::vector<std::string>{"unzip"}), result.missing_programs);

  MakeProgram(bindir_, ProgramName("unzip"));
  result = check_ftn_archivers("ZIP", arcs, path_);
  EXPECT_TRUE(result.ok());
  EXPECT_TRUE(result.missing_programs.empty());
}

TEST_F(ArchiverCheckTest, BlankCompressionUsesZip) {
  const auto result = check_ftn_archivers("", zip_arcs(), path_);
  EXPECT_EQ("ZIP", result.compression_type);
  EXPECT_EQ((std::vector<std::string>{"zip", "unzip"}), result.missing_programs);
}

TEST_F(ArchiverCheckTest, PktNeedsNoArchiver) {
  auto result = check_ftn_archivers("PKT", zip_arcs(), path_);
  EXPECT_FALSE(result.needs_archiver);
  EXPECT_TRUE(result.ok());
  result = check_ftn_archivers("pkt", zip_arcs(), path_);
  EXPECT_TRUE(result.ok());
}

TEST_F(ArchiverCheckTest, SameProgramListedOnce) {
  const std::vector<arcrec> arcs{make_arc("ARC", "arj a %1", "arj e %1")};
  const auto result = check_ftn_archivers("ARC", arcs, path_);
  EXPECT_EQ((std::vector<std::string>{"arj"}), result.missing_programs);
}

TEST_F(ArchiverCheckTest, UnknownCompressionTypeFallsBackToZip) {
  // networkf falls back to ZIP when the Compression type has no archiver record,
  // so the check reports the ZIP programs.
  const auto result = check_ftn_archivers("LZH", zip_arcs(), path_);
  EXPECT_TRUE(result.archiver_configured);
  EXPECT_EQ("ZIP", result.compression_type);
  EXPECT_EQ((std::vector<std::string>{"zip", "unzip"}), result.missing_programs);
  EXPECT_FALSE(result.ok());

  const auto lines = ftn_archiver_warning_lines(result);
  ASSERT_FALSE(lines.empty());
  EXPECT_EQ("Warning: Compression ZIP needs archiver programs not found on PATH:", lines.front());
  ExpectLinesFit(lines);

  MakeProgram(bindir_, ProgramName("zip"));
  MakeProgram(bindir_, ProgramName("unzip"));
  const auto ok_result = check_ftn_archivers("lzh", zip_arcs(), path_);
  EXPECT_EQ("ZIP", ok_result.compression_type);
  EXPECT_TRUE(ok_result.ok());
}

TEST_F(ArchiverCheckTest, ConfiguredCompressionTypeDoesNotFallBack) {
  const std::vector<arcrec> arcs{make_arc("ZIP", "zip -j \"%1\" %2", "unzip -o -j -C \"%1\" %2"),
                                 make_arc("ARC", "pkpak -a %1 %2", "pkunpak -e %1 %2")};
  MakeProgram(bindir_, ProgramName("zip"));
  MakeProgram(bindir_, ProgramName("unzip"));
  const auto result = check_ftn_archivers("ARC", arcs, path_);
  EXPECT_EQ("ARC", result.compression_type);
  EXPECT_EQ((std::vector<std::string>{"pkpak", "pkunpak"}), result.missing_programs);
}

TEST_F(ArchiverCheckTest, UnknownCompressionTypeAndNoZip) {
  const std::vector<arcrec> arcs{make_arc("ARC", "pkpak -a %1 %2", "pkunpak -e %1 %2")};
  const auto result = check_ftn_archivers("LZH", arcs, path_);
  EXPECT_FALSE(result.archiver_configured);
  EXPECT_EQ("ZIP", result.compression_type);
  EXPECT_TRUE(result.missing_programs.empty());
  EXPECT_FALSE(result.ok());

  const auto lines = ftn_archiver_warning_lines(result);
  ASSERT_FALSE(lines.empty());
  EXPECT_EQ("Warning: Compression ZIP is not configured in", lines.front());
  ExpectLinesFit(lines);
}

TEST_F(ArchiverCheckTest, EmptyAddCommand) {
  MakeProgram(bindir_, ProgramName("unzip"));
  const std::vector<arcrec> arcs{make_arc("ZIP", "", "unzip -o -j -C \"%1\" %2")};
  const auto result = check_ftn_archivers("ZIP", arcs, path_);
  EXPECT_TRUE(result.missing_add_command);
  EXPECT_FALSE(result.missing_extract_command);
  EXPECT_TRUE(result.missing_programs.empty());
  EXPECT_FALSE(result.ok());

  const auto lines = ftn_archiver_warning_lines(result);
  ASSERT_GE(lines.size(), 2u);
  EXPECT_EQ("Warning: The add command for Compression ZIP is", lines.at(0));
  EXPECT_EQ("empty in A) Archive Configuration.", lines.at(1));
  ExpectLinesFit(lines);
}

TEST_F(ArchiverCheckTest, EmptyExtractCommand) {
  MakeProgram(bindir_, ProgramName("zip"));
  const std::vector<arcrec> arcs{make_arc("ZIP", "zip -j \"%1\" %2", "   ")};
  const auto result = check_ftn_archivers("ZIP", arcs, path_);
  EXPECT_FALSE(result.missing_add_command);
  EXPECT_TRUE(result.missing_extract_command);
  EXPECT_FALSE(result.ok());

  const auto lines = ftn_archiver_warning_lines(result);
  ASSERT_GE(lines.size(), 1u);
  EXPECT_EQ("Warning: The extract command for Compression ZIP is", lines.at(0));
  ExpectLinesFit(lines);
}

TEST_F(ArchiverCheckTest, EmptyCommandsAndMissingProgram) {
  const std::vector<arcrec> arcs{make_arc("ZIP", "  ", "unzip -o %1")};
  const auto result = check_ftn_archivers("ZIP", arcs, path_);
  EXPECT_TRUE(result.missing_add_command);
  EXPECT_EQ((std::vector<std::string>{"unzip"}), result.missing_programs);

  const auto lines = ftn_archiver_warning_lines(result);
  EXPECT_TRUE(Contains(lines, "The add command for Compression ZIP is"));
  EXPECT_TRUE(Contains(lines, "needs archiver programs not found on PATH:"));
  EXPECT_TRUE(Contains(lines, "  unzip"));
  ExpectLinesFit(lines);

  const std::vector<arcrec> both{make_arc("ZIP", "", "")};
  const auto both_result = check_ftn_archivers("ZIP", both, path_);
  EXPECT_TRUE(both_result.missing_add_command);
  EXPECT_TRUE(both_result.missing_extract_command);
  const auto both_lines = ftn_archiver_warning_lines(both_result);
  ASSERT_FALSE(both_lines.empty());
  EXPECT_EQ("Warning: The add and extract commands for Compression ZIP are", both_lines.front());
  ExpectLinesFit(both_lines);
}

TEST_F(ArchiverCheckTest, LegacyRecordWithoutNulTerminators) {
  // Legacy arcrec fields may fill the whole array without a terminating NUL.
  arcrec a{};
  // All 4 bytes used, so there is no terminating NUL: extension "ZIPZ".
  std::memcpy(a.extension, "ZIPZ", sizeof(a.extension));
  std::memset(a.arca, 'x', sizeof(a.arca));
  std::memset(a.arce, 'y', sizeof(a.arce));
  const std::vector<arcrec> arcs{a};

  const auto result = check_ftn_archivers("ZIPZ", arcs, path_);
  EXPECT_TRUE(result.archiver_configured);
  ASSERT_EQ(2u, result.missing_programs.size());
  EXPECT_EQ(std::string(sizeof(a.arca), 'x'), result.missing_programs.at(0));
  EXPECT_EQ(std::string(sizeof(a.arce), 'y'), result.missing_programs.at(1));
}

TEST(ArchiverWarningLines, EmptyWhenNothingMissing) {
  FtnArchiverCheckResult result;
  result.compression_type = "ZIP";
  EXPECT_TRUE(result.ok());
  EXPECT_TRUE(ftn_archiver_warning_lines(result).empty());
}

TEST(ArchiverWarningLines, NamesMissingProgramsOnSeparateLines) {
  FtnArchiverCheckResult result;
  result.compression_type = "ZIP";
  result.missing_programs = {"zip", "unzip"};
  const auto lines = ftn_archiver_warning_lines(result);
  ASSERT_GE(lines.size(), 3u);
  EXPECT_EQ("Warning: Compression ZIP needs archiver programs not found on PATH:", lines.front());
  EXPECT_EQ("  zip", lines.at(1));
  EXPECT_EQ("  unzip", lines.at(2));
  for (const auto& l : lines) {
    EXPECT_LE(l.size(), 72u) << l;
  }
}

TEST(ArchiverWarningLines, LongLinesAreTruncatedTo72) {
  FtnArchiverCheckResult result;
  result.compression_type = "ZIP";
  const std::string long_path = "/" + std::string(200, 'a') + "/zip";
  result.missing_programs = {long_path, "/opt/" + std::string(80, 'b') + "/unzip"};
  const auto lines = ftn_archiver_warning_lines(result);
  ASSERT_GE(lines.size(), 3u);
  for (const auto& l : lines) {
    EXPECT_LE(l.size(), 72u) << l;
  }
  EXPECT_EQ(72u, lines.at(1).size());
  EXPECT_EQ("...", lines.at(1).substr(69));
  EXPECT_EQ(72u, lines.at(2).size());

  // A very long, unconfigured compression type is shortened too.
  FtnArchiverCheckResult unknown;
  unknown.compression_type = std::string(100, 'Q');
  unknown.archiver_configured = false;
  for (const auto& l : ftn_archiver_warning_lines(unknown)) {
    EXPECT_LE(l.size(), 72u) << l;
  }
}
