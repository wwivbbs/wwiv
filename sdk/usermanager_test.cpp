/**************************************************************************/
/*                                                                        */
/*                             WWIV Version 5.x                           */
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
/**************************************************************************/
#include "sdk/usermanager.h"

#include "core/file.h"
#include "core/test/file_helper.h"
#include "sdk/config.h"
#include "sdk/instance.h"
#include "sdk/names.h"
#include "sdk/sdk_helper.h"
#include "sdk/user.h"

#include "gtest/gtest.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::core::test;
using namespace wwiv::sdk;

namespace fs = std::filesystem;

class UserLstBackupTest : public testing::Test {
protected:
  void SetUp() override {
    datadir_ = helper_.TempDir();
    backup_ = datadir_ / "user.lst.backup.pre-password-hash";
  }

  void write(const fs::path& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary);
    out << contents;
  }

  std::string read(const fs::path& path) const {
    return helper_.ReadFile(path);
  }

  FileHelper helper_;
  fs::path datadir_;
  fs::path backup_;
};

TEST_F(UserLstBackupTest, CopiesUserLstOnce) {
  write(datadir_ / "user.lst", "plain text passwords");

  EXPECT_TRUE(backup_user_lst_before_password_hash(datadir_));

  ASSERT_TRUE(fs::exists(backup_));
  EXPECT_EQ("plain text passwords", read(backup_));
  EXPECT_FALSE(fs::exists(datadir_ / "user.lst.backup.pre-password-hash.tmp"));
}

TEST_F(UserLstBackupTest, NeverOverwritesAnExistingBackup) {
  write(datadir_ / "user.lst", "plain text passwords");
  ASSERT_TRUE(backup_user_lst_before_password_hash(datadir_));

  // Later writes replace the plain text passwords with hashes.
  write(datadir_ / "user.lst", "hashed passwords");
  EXPECT_TRUE(backup_user_lst_before_password_hash(datadir_));

  EXPECT_EQ("plain text passwords", read(backup_));
}

TEST_F(UserLstBackupTest, NoUserLstIsNotAnError) {
  EXPECT_TRUE(backup_user_lst_before_password_hash(datadir_));
  EXPECT_FALSE(fs::exists(backup_));
}

TEST_F(UserLstBackupTest, StaleTempFilesDoNotBreakTheBackup) {
  write(datadir_ / "user.lst", "plain text passwords");
  // Left behind by the first version of this code, and by another process
  // that crashed while copying.
  write(datadir_ / "user.lst.backup.pre-password-hash.tmp", "stale");
  fs::create_directory(datadir_ / "user.lst.backup.pre-password-hash.tmp.999999.0");

  EXPECT_TRUE(backup_user_lst_before_password_hash(datadir_));

  ASSERT_TRUE(fs::exists(backup_));
  EXPECT_EQ("plain text passwords", read(backup_));
}

TEST_F(UserLstBackupTest, ExistingBackupIsKeptWhenCreatedMeanwhile) {
  write(datadir_ / "user.lst", "plain text passwords");
  // Several threads, as several nodes could, try to make the backup at once.
  std::vector<std::thread> threads;
  std::atomic<int> failures{0};
  for (auto i = 0; i < 8; i++) {
    threads.emplace_back([&] {
      if (!backup_user_lst_before_password_hash(datadir_)) {
        failures++;
      }
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  EXPECT_EQ(0, failures.load());
  ASSERT_TRUE(fs::exists(backup_));
  EXPECT_EQ("plain text passwords", read(backup_));

  // No temporary files are left behind.
  for (const auto& entry : fs::directory_iterator(datadir_)) {
    const auto name = entry.path().filename().string();
    if (name.find(".tmp.") != std::string::npos &&
        name != "user.lst.backup.pre-password-hash.tmp.999999.0") {
      ADD_FAILURE() << "Temporary file left behind: " << name;
    }
  }
}

#if !defined(_WIN32) && !defined(__OS2__)
TEST_F(UserLstBackupTest, BackupIsOwnerReadWriteOnly) {
  write(datadir_ / "user.lst", "plain text passwords");
  fs::permissions(datadir_ / "user.lst", fs::perms::owner_read | fs::perms::owner_write |
                                             fs::perms::group_read | fs::perms::others_read);

  EXPECT_TRUE(backup_user_lst_before_password_hash(datadir_));

  const auto perms = fs::status(backup_).permissions();
  EXPECT_EQ(fs::perms::owner_read | fs::perms::owner_write,
            perms & (fs::perms::owner_all | fs::perms::group_all | fs::perms::others_all));
}
#endif

// Makes the backup use the path for file systems without hard links, and
// turns it off again even if the test fails.
class NoHardLinksForTest {
public:
  NoHardLinksForTest() { set_user_lst_backup_force_no_hard_links_for_test(true); }
  ~NoHardLinksForTest() { set_user_lst_backup_force_no_hard_links_for_test(false); }
};

TEST_F(UserLstBackupTest, NoHardLinks_RenamesTheCompleteTempFile) {
  const NoHardLinksForTest no_hard_links;
  write(datadir_ / "user.lst", "plain text passwords");

  EXPECT_TRUE(backup_user_lst_before_password_hash(datadir_));

  ASSERT_TRUE(fs::exists(backup_));
  EXPECT_EQ("plain text passwords", read(backup_));
  for (const auto& entry : fs::directory_iterator(datadir_)) {
    EXPECT_EQ(std::string::npos, entry.path().filename().string().find(".tmp."))
        << "Temporary file left behind: " << entry.path();
  }

  // An existing backup is never replaced.
  write(datadir_ / "user.lst", "hashed passwords");
  EXPECT_TRUE(backup_user_lst_before_password_hash(datadir_));
  EXPECT_EQ("plain text passwords", read(backup_));
}

TEST_F(UserLstBackupTest, NoHardLinks_ConcurrentCallsMakeOneCompleteBackup) {
  const NoHardLinksForTest no_hard_links;
  write(datadir_ / "user.lst", "plain text passwords");
  std::vector<std::thread> threads;
  std::atomic<int> failures{0};
  for (auto i = 0; i < 8; i++) {
    threads.emplace_back([&] {
      if (!backup_user_lst_before_password_hash(datadir_)) {
        failures++;
      }
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  EXPECT_EQ(0, failures.load());
  ASSERT_TRUE(fs::exists(backup_));
  EXPECT_EQ("plain text passwords", read(backup_));
  for (const auto& entry : fs::directory_iterator(datadir_)) {
    EXPECT_EQ(std::string::npos, entry.path().filename().string().find(".tmp."))
        << "Temporary file left behind: " << entry.path();
  }
}

TEST_F(UserLstBackupTest, FailedCopyLeavesNoBackup) {
  write(datadir_ / "user.lst", "plain text passwords");
  // Make user.lst unreadable by replacing it with a directory, so the copy fails.
  fs::remove(datadir_ / "user.lst");
  fs::create_directory(datadir_ / "user.lst");

  EXPECT_FALSE(backup_user_lst_before_password_hash(datadir_));

  EXPECT_FALSE(fs::exists(backup_));
}

class UserManagerTest : public testing::Test {
public:
  UserManagerTest() : um(helper.config()) {
    for (auto i = 1; i <= 2; i++) {
      User u{};
      u.set_name(i == 1 ? "SYSOP" : "ALICE");
      u.sl(10);
      EXPECT_TRUE(um.writeuser(u, i));
    }
    Names names(helper.config());
    names.Add("SYSOP", 1);
    names.Add("ALICE", 2);
    names.Save();
  }

  void SetNode(int node, int user_number, bool online) {
    instancerec ir{};
    ir.number = static_cast<int16_t>(node);
    ir.user = static_cast<int16_t>(user_number);
    ir.flags = online ? INST_FLAGS_ONLINE : INST_FLAGS_NONE;
    Instances instances(helper.config());
    ASSERT_TRUE(instances.upsert(node, ir));
  }

  [[nodiscard]] bool Signalled(int node) const {
    return File::Exists(FilePath(helper.config().scratch_dir(node), READUSER_SEMAPHORE));
  }

  SdkHelper helper;
  UserManager um;
};

TEST_F(UserManagerTest, SaveSysopEdits_KeepsWhatChangedMeanwhile) {
  const auto before = um.readuser(2).value();
  auto after = before;
  after.sl(50);

  // Mail arrives while the sysop has the record open.
  auto disk = before;
  disk.email_waiting(3);
  ASSERT_TRUE(um.writeuser(disk, 2));

  ASSERT_TRUE(um.save_sysop_edits(2, before, after));

  const auto user = um.readuser(2).value();
  EXPECT_EQ(50, user.sl());
  EXPECT_EQ(3, user.email_waiting());
}

TEST_F(UserManagerTest, SaveSysopEdits_SignalsEveryNodeTheUserIsOn) {
  SetNode(1, 2, true);
  SetNode(2, 1, true);
  SetNode(3, 2, true);
  SetNode(4, 2, false);
  const auto before = um.readuser(2).value();
  ASSERT_TRUE(um.save_sysop_edits(2, before, before));
  EXPECT_FALSE(Signalled(1)) << "Nothing changed";

  auto after = before;
  after.sl(50);
  ASSERT_TRUE(um.save_sysop_edits(2, before, after));

  EXPECT_TRUE(Signalled(1));
  EXPECT_FALSE(Signalled(2));
  EXPECT_TRUE(Signalled(3));
  EXPECT_FALSE(Signalled(4));
}

TEST_F(UserManagerTest, IsUserOnline) {
  EXPECT_FALSE(is_user_online(helper.config(), 2)) << "No instance.dat";
  SetNode(1, 2, false);
  EXPECT_FALSE(is_user_online(helper.config(), 2));
  SetNode(3, 2, true);
  EXPECT_TRUE(is_user_online(helper.config(), 2));
  EXPECT_FALSE(is_user_online(helper.config(), 1));
}
