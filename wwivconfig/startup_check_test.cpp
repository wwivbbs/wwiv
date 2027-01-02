/**************************************************************************/
/*                                                                        */
/*                  WWIV Initialization Utility Version 5                 */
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

#include "wwivconfig/startup_check.h"

#include "core/test/file_helper.h"
#include "gtest/gtest.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace wwiv::wwivconfig {
namespace {

namespace fs = std::filesystem;

class StartupCheckTest : public ::testing::Test {
protected:
  void SetUp() override {
    base = helper.TempDir();
    board = base / "wwiv";
    fresh = base / "fresh";
    build = base / "build";
    fs::create_directories(board);
    fs::create_directories(fresh);
    fs::create_directories(build);
  }

  static void Touch(const fs::path& p) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << "test";
  }

  static void WriteConfig(const fs::path& p) {
    fs::create_directories(p.parent_path());
    if (p.filename() == "config.dat") {
      Touch(p);
      return;
    }
    std::ofstream(p) << R"({"version": 1, "config": {"header": {"config_revision_number": 5}, )"
                     << R"("datadir": "data", "systemname": "My WWIV BBS", )"
                     << R"("sysopname": "The New Sysop"}})";
  }

  static void ExpectAction(StartupAction expected, const StartupCheck& check) {
    EXPECT_EQ(static_cast<int>(expected), static_cast<int>(check.action)) << check.error;
    if (expected == StartupAction::Refuse) {
      EXPECT_NE(std::string::npos, check.error.find("main BBS directory"));
    } else {
      EXPECT_TRUE(check.error.empty()) << check.error;
    }
  }

  core::test::FileHelper helper;
  fs::path base, board, fresh, build;
};

TEST_F(StartupCheckTest, FreshEmptyDirectory) {
  ExpectAction(StartupAction::Initialize, check_startup(fresh, fresh, {build}));
  EXPECT_TRUE(fs::is_empty(fresh));
}

TEST_F(StartupCheckTest, FreshInstallerDirectory) {
  for (const auto* name :
       {"wwivconfig.exe", "install.cmd", "install.ps1", "wwiv.ini", "inifiles.zip", "data.zip",
        "menus.zip", "gfiles.zip", "data/menu_commands.json", "data/regions.dat", "data/wfc.dat",
        "data/regions/region.txt", "gfiles/logon.msg"}) {
    Touch(fresh / name);
  }
  ExpectAction(StartupAction::Initialize, check_startup(fresh, fresh, {fresh}));
}

TEST_F(StartupCheckTest, ExistingBoardsOpenNormally) {
  WriteConfig(board / "config.json");
  Touch(board / "data" / "user.lst");
  ExpectAction(StartupAction::OpenExisting, check_startup(board, board, {board}));
  fs::remove(board / "config.json");
  Touch(board / "config.dat");
  ExpectAction(StartupAction::OpenExisting, check_startup(board, board, {board}));
}

TEST_F(StartupCheckTest, EquivalentPathsAreAllowed) {
  ExpectAction(StartupAction::Initialize, check_startup(fresh, ".", {build}));
  auto trailing = fresh.native();
  trailing += fs::path::preferred_separator;
  ExpectAction(StartupAction::Initialize, check_startup(fresh, fs::path(trailing), {build}));
  ExpectAction(StartupAction::Initialize, check_startup(fresh, "../fresh", {build}));
}

TEST_F(StartupCheckTest, DifferentBbsDirectoryIsRefused) {
  WriteConfig(board / "config.json");
  for (const auto& cwd : {fresh, build, base}) {
    const auto check = check_startup(cwd, board, {build});
    ExpectAction(StartupAction::Refuse, check);
    EXPECT_NE(std::string::npos, check.error.find(board.string())) << check.error;
  }
  // The current directory being an existing board does not make another board safe.
  Touch(fresh / "config.json");
  ExpectAction(StartupAction::Refuse, check_startup(fresh, board, {build}));
  ExpectAction(StartupAction::Refuse, check_startup(board, base / "missing", {build}));
  ExpectAction(StartupAction::Refuse, check_startup(board, "", {build}));
  ExpectAction(StartupAction::Refuse, check_startup("", board, {build}));
}

TEST_F(StartupCheckTest, SubdirectoriesOfExistingBoardAreRefused) {
  for (const auto* config : {"config.json", "config.dat"}) {
    WriteConfig(board / config);
    for (const auto* sub : {"data", "data/regions", "msgs", "dloads/sysop"}) {
      const auto dir = board / sub;
      fs::create_directories(dir);
      const auto check = check_startup(dir, dir, {build});
      ExpectAction(StartupAction::Refuse, check);
      EXPECT_NE(std::string::npos, check.error.find("run wwivconfig again: " + board.string()))
          << check.error;
      EXPECT_FALSE(fs::exists(dir / "config.json"));
    }
    fs::remove(board / config);
  }
}

TEST_F(StartupCheckTest, ExecutableFromAnotherBoardIsRefused) {
  WriteConfig(board / "config.json");
  const auto check = check_startup(fresh, fresh, {build, board});
  ExpectAction(StartupAction::Refuse, check);
  EXPECT_NE(std::string::npos, check.error.find(board.string())) << check.error;
  EXPECT_TRUE(fs::is_empty(fresh));
}

TEST_F(StartupCheckTest, ExistingDataWithoutConfigurationIsRefused) {
  for (const auto* name : {"status.dat", "user.lst", "user.qsc", "names.lst", "subs.json",
                           "subs.dat", "dirs.json", "dirs.dat", "wwivd.json"}) {
    const auto p = board / "data" / name;
    Touch(p);
    ExpectAction(StartupAction::Refuse, check_startup(board, board, {build}));
    // Running directly inside the data directory is refused too.
    ExpectAction(StartupAction::Refuse, check_startup(board / "data", board / "data", {build}));
    fs::remove(p);
    EXPECT_FALSE(fs::exists(board / "config.json"));
  }
  Touch(board / "data" / "user.lst");
  fs::create_directories(board / "msgs");
  ExpectAction(StartupAction::Refuse, check_startup(board / "msgs", board / "msgs", {build}));
}

TEST_F(StartupCheckTest, ExistingBoardInsideAnotherBoardStillOpens) {
  WriteConfig(board / "config.json");
  const auto nested = board / "second";
  Touch(nested / "config.json");
  ExpectAction(StartupAction::OpenExisting, check_startup(nested, nested, {board}));
}

TEST_F(StartupCheckTest, FindsInvokedExecutableDirectoryThroughSymlinks) {
  const auto executable = build / "wwivconfig";
  Touch(executable);
  auto dirs = executable_directories(executable.string().c_str(), fresh);
  ASSERT_FALSE(dirs.empty());
  EXPECT_TRUE(fs::equivalent(build, dirs.front()));

  std::error_code ec;
  fs::create_symlink(executable, board / "wwivconfig", ec);
  if (ec) {
    GTEST_SKIP() << "Cannot create symbolic links: " << ec.message();
  }
  // A directory symlink also names the same BBS directory.
  fs::create_directory_symlink(fresh, base / "fresh-link", ec);
  if (!ec) {
    ExpectAction(StartupAction::Initialize, check_startup(fresh, base / "fresh-link", {build}));
  }

  WriteConfig(board / "config.json");
  const auto link = board / "wwivconfig";
  dirs = executable_directories(link.string().c_str(), fresh);
  ExpectAction(StartupAction::Refuse, check_startup(fresh, fresh, dirs));

  fs::create_symlink(base / "missing.json", fresh / "config.json", ec);
  if (!ec) {
    ExpectAction(StartupAction::Refuse, check_startup(fresh, fresh, {build}));
  }
}

TEST_F(StartupCheckTest, UnrelatedNearbyJsonDoesNotBlockFreshInstall) {
  for (const auto& dir : {base, build}) {
    std::ofstream(dir / "config.json") << R"({"auths": {}})";
  }
  Touch(base / "data" / "menu_commands.json");
  const auto child = fresh / "nested";
  fs::create_directories(child);
  ExpectAction(StartupAction::Initialize, check_startup(fresh, fresh, {build}));
  ExpectAction(StartupAction::Initialize, check_startup(child, child, {build}));
  EXPECT_TRUE(fs::is_empty(child));

  // The same unrelated file in the current directory still opens as before.
  std::ofstream(fresh / "config.json") << R"({"auths": {}})";
  ExpectAction(StartupAction::OpenExisting, check_startup(fresh, fresh, {build}));
  fs::remove(fresh / "config.json");

  // A legacy configuration is still a WWIV board, even beside unrelated JSON.
  Touch(base / "config.dat");
  ExpectAction(StartupAction::Refuse, check_startup(child, child, {build}));
}

TEST_F(StartupCheckTest, WwivJsonInParentBlocksFreshInstall) {
  for (const auto* key : {"header", "systemname", "sysopname", "datadir"}) {
    std::ofstream(board / "config.json")
        << "{\n  \"version\": 1,\n  \"config\": {\n    \"" << key << "\": \"test\"\n  }\n}\n";
    for (const auto* sub : {"data", "data/regions"}) {
      const auto child = board / sub;
      fs::create_directories(child);
      const auto check = check_startup(child, child, {build});
      ExpectAction(StartupAction::Refuse, check);
      EXPECT_NE(std::string::npos,
                check.error.find("run wwivconfig again: " + board.string() + "\n"))
          << check.error;
      EXPECT_FALSE(fs::exists(child / "config.json"));
    }
  }
}

TEST_F(StartupCheckTest, NearbyJsonCanBeRecognizedByBoardData) {
  std::ofstream(board / "config.json") << "incomplete";
  Touch(board / "data" / "user.lst");
  const auto child = board / "msgs" / "nested";
  fs::create_directories(child);
  ExpectAction(StartupAction::Refuse, check_startup(child, child, {build}));
  ExpectAction(StartupAction::Refuse, check_startup(fresh, fresh, {board}));
}

TEST_F(StartupCheckTest, NearbyJsonInspectionIsLimitedToPrefix) {
  std::string contents = "{\"padding\": \"";
  contents.append(4096, 'x');
  contents += R"(", "config": {"systemname": "Late"}})";
  std::ofstream(base / "config.json") << contents;
  ExpectAction(StartupAction::Initialize, check_startup(fresh, fresh, {build}));

  for (const auto* other : {R"([])", R"({"description": "\"config\": {\"systemname\": \"x\"}"})",
                            R"({"config": {"other": 1}, "systemname": "x"})", ""}) {
    std::ofstream(base / "config.json") << other;
    ExpectAction(StartupAction::Initialize, check_startup(fresh, fresh, {build}));
  }
}

TEST_F(StartupCheckTest, UnreadableNearbyJsonIsHandled) {
  const auto json = base / "config.json";
  fs::create_directory(json);
  ExpectAction(StartupAction::Initialize, check_startup(fresh, fresh, {build}));
  fs::remove(json);

  std::error_code ec;
  fs::create_symlink(base / "missing.json", json, ec);
  if (!ec) {
    ExpectAction(StartupAction::Refuse, check_startup(base, base, {build}));
    ExpectAction(StartupAction::Initialize, check_startup(fresh, fresh, {build}));
    const auto child = fresh / "nested";
    fs::create_directories(child);
    ExpectAction(StartupAction::Initialize, check_startup(child, child, {build}));
    fs::remove(json);
  }

#ifndef _WIN32
  WriteConfig(json);
  fs::permissions(json, fs::perms::none);
  if (::geteuid() != 0) {
    const auto child = fresh / "nested";
    fs::create_directories(child);
    ExpectAction(StartupAction::Initialize, check_startup(child, child, {build}));
    Touch(base / "data" / "status.dat");
    ExpectAction(StartupAction::Refuse, check_startup(child, child, {build}));
  }
  fs::permissions(json, fs::perms::owner_read | fs::perms::owner_write);
#endif
}

TEST_F(StartupCheckTest, RelativeCurrentDirectoryAndTrailingSeparators) {
  struct RestoreDirectory {
    fs::path saved = fs::current_path();
    ~RestoreDirectory() {
      std::error_code ec;
      fs::current_path(saved, ec);
    }
  } restore;
  fs::current_path(fresh);
  ExpectAction(StartupAction::Initialize, check_startup(".", ".", {build}));
  fs::current_path(base);
  ExpectAction(StartupAction::Initialize, check_startup("fresh", fresh, {build}));

  const auto missing = base / "missing";
  const fs::path trailing(missing.native() + fs::path::preferred_separator);
  const auto check = check_startup(fresh, trailing, {build});
  ExpectAction(StartupAction::Refuse, check);
  EXPECT_NE(std::string::npos, check.error.find("not a directory: " + missing.string() + "\n"))
      << check.error;
}

#ifndef _WIN32
TEST_F(StartupCheckTest, EmptyOrUnsetPathDoesNotSearchCurrentDirectory) {
  struct RestorePath {
    bool existed = std::getenv("PATH") != nullptr;
    std::string saved = existed ? std::getenv("PATH") : "";
    ~RestorePath() {
      if (existed) {
        ::setenv("PATH", saved.c_str(), 1);
      } else {
        ::unsetenv("PATH");
      }
    }
  } restore;

  const char* name = "wwivconfig-startup-path-test";
  const auto executable = fresh / name;
  Touch(executable);
  fs::permissions(executable, fs::perms::owner_all);

  auto finds_current = [&]() {
    for (const auto& dir : executable_directories(name, fresh)) {
      std::error_code ec;
      if (fs::equivalent(dir, fresh, ec) && !ec) {
        return true;
      }
    }
    return false;
  };

  ASSERT_EQ(0, ::setenv("PATH", fresh.c_str(), 1));
  EXPECT_TRUE(finds_current());

  ASSERT_EQ(0, ::setenv("PATH", "", 1));
  EXPECT_FALSE(finds_current());

  ASSERT_EQ(0, ::unsetenv("PATH"));
  EXPECT_FALSE(finds_current());

  // An explicit separator still identifies the current directory on POSIX.
  ASSERT_EQ(0, ::setenv("PATH", ":", 1));
  EXPECT_TRUE(finds_current());
}
#endif

} // namespace
} // namespace wwiv::wwivconfig
