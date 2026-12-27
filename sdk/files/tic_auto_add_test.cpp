/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2026, WWIV Software Services                  */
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
#include "sdk/files/tic_auto_add.h"

#include "core/file.h"
#include "core/jsonfile.h"
#include "core/semaphore_file.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "gtest/gtest.h"
#include "sdk/conf/conf.h"
#include "sdk/conf/conf_cereal.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/files/tic.h"
#include "sdk/net/net.h"
#include <filesystem>
#include <random>
#include <string>

using namespace wwiv::core;
using namespace wwiv::core::test;
using namespace wwiv::sdk;
using namespace wwiv::sdk::files;
using namespace wwiv::sdk::net;
using namespace wwiv::strings;

namespace {

class TicAutoAddTest : public ::testing::Test {
protected:
  TicAutoAddTest() {
    data_ = helper_.Dir("data");
    dloads_ = helper_.Dir("dloads");
    netdir_ = helper_.Dir("net");
    helper_.Mkdir("data");
    helper_.Mkdir("dloads");
    helper_.Mkdir("net");
    config_.set_paths_for_test(data_, helper_.Dir("msgs"), helper_.Dir("gfiles"), helper_.Dir("menus"), dloads_, helper_.Dir("scripts"));
    config_.max_dirs(64);

    std::random_device rd{};
    uuid_generator generator(rd);
    net_.type = network_type_t::ftn;
    net_.name = "fidonet";
    net_.dir = netdir_;
    net_.uuid = generator.generate();
    net_.settings.auto_add = true;
    net_.settings.auto_add_ini = "backbone.ini";

    dirs_ = std::make_unique<Dirs>(data_, 0);
    dirs_->Save();
  }

  void WriteIni(const std::string& contents) {
    helper_.CreateTempFile("net/backbone.ini", contents);
  }

  void WriteDirConfs(const std::vector<char>& keys) {
    conference_file_t cf{};
    for (const auto k : keys) {
      cf.dirs.insert(conference_t{wwiv::sdk::key_t(k), std::string("Conf ") + k, ""});
    }
    JsonFile f(wwiv::core::FilePath(data_, "conference.json"), "conf", cf, 1);
    ASSERT_TRUE(f.Save());
  }

  Tic MakeTic(const std::string& area, const std::string& areadesc = "") {
    Tic t(helper_.TempDir());
    t.area = area;
    t.area_description = areadesc;
    return t;
  }

  tic_auto_add_settings_t EnabledSettings() {
    tic_auto_add_settings_t s;
    s.enabled = true;
    s.base_path = dloads_ / "tic";
    s.max_dirs = 64;
    return s;
  }

  FileHelper helper_;
  Config config_{helper_.TempDir()};
  Network net_{};
  std::filesystem::path data_;
  std::filesystem::path dloads_;
  std::filesystem::path netdir_;
  std::unique_ptr<Dirs> dirs_;
};

} // namespace

TEST_F(TicAutoAddTest, Settings_DisabledWhenNetworkAutoAddOff) {
  WriteIni("[backbone]\nconf = A\n[tic]\nauto_add = true\n");
  net_.settings.auto_add = false;
  const auto s = LoadTicAutoAddSettings(config_, net_);
  EXPECT_FALSE(s.enabled);
}

TEST_F(TicAutoAddTest, Settings_DisabledWithoutTicSection) {
  // EchoMail auto-add only: no [tic] section, so file areas are not auto-added.
  WriteIni("[backbone]\nuplink = 1:229/426\nconf = A\nmaxmsgs = 5000\nstorage_type = 2\n");
  const auto s = LoadTicAutoAddSettings(config_, net_);
  EXPECT_FALSE(s.enabled);
}

TEST_F(TicAutoAddTest, Settings_DisabledWhenTicAutoAddFalse) {
  WriteIni("[backbone]\nconf = A\n[tic]\nauto_add = false\n");
  const auto s = LoadTicAutoAddSettings(config_, net_);
  EXPECT_FALSE(s.enabled);
}

TEST_F(TicAutoAddTest, Settings_EnabledWithDefaults) {
  WriteIni("[backbone]\nuplink = 1:229/426\nconf = A\nmaxmsgs = 5000\nstorage_type = 2\n"
           "[tic]\nauto_add = true\n");
  const auto s = LoadTicAutoAddSettings(config_, net_);
  EXPECT_TRUE(s.enabled);
  EXPECT_EQ(s.base_path, (dloads_ / "tic").lexically_normal());
  EXPECT_EQ(s.acs, "user.sl >= 10");
  EXPECT_EQ(s.maxfiles, 500);
  // conf is read from [tic] only and never inherited from [backbone].
  EXPECT_TRUE(s.conf.empty());
  EXPECT_EQ(s.max_dirs, 64);
}

TEST_F(TicAutoAddTest, Settings_ConfValidatedAgainstDirsConf) {
  WriteDirConfs({'B', 'F'});

  // Missing [tic] conf falls back to the first directory conference, not [backbone].
  WriteIni("[backbone]\nconf = A\n[tic]\nauto_add = true\n");
  EXPECT_EQ(LoadTicAutoAddSettings(config_, net_).conf, "B");

  // Valid [tic] conf key is kept.
  WriteIni("[tic]\nauto_add = true\nconf = f\n");
  EXPECT_EQ(LoadTicAutoAddSettings(config_, net_).conf, "F");

  // Invalid keys are dropped while valid keys are kept.
  WriteIni("[tic]\nauto_add = true\nconf = ZF\n");
  EXPECT_EQ(LoadTicAutoAddSettings(config_, net_).conf, "F");

  // All-invalid conf falls back to the first directory conference.
  WriteIni("[tic]\nauto_add = true\nconf = Z\n");
  EXPECT_EQ(LoadTicAutoAddSettings(config_, net_).conf, "B");
}

TEST_F(TicAutoAddTest, Settings_TicOverrides) {
  WriteIni("[backbone]\nconf = A\n[tic]\nauto_add = yes\npath = dloads/filebone\n"
           "acs = user.sl >= 20\nmaxfiles = 1234\nconf = F\n");
  const auto s = LoadTicAutoAddSettings(config_, net_);
  EXPECT_TRUE(s.enabled);
  EXPECT_EQ(s.base_path, (helper_.TempDir() / "dloads" / "filebone").lexically_normal());
  EXPECT_EQ(s.acs, "user.sl >= 20");
  EXPECT_EQ(s.maxfiles, 1234);
  EXPECT_EQ(s.conf, "F");
}

TEST_F(TicAutoAddTest, IsSafeTicAreaTag) {
  EXPECT_TRUE(IsSafeTicAreaTag("DOORS"));
  EXPECT_TRUE(IsSafeTicAreaTag("FSX_INFO"));
  EXPECT_TRUE(IsSafeTicAreaTag("WWIV.5"));
  EXPECT_TRUE(IsSafeTicAreaTag("A-B+C"));
  EXPECT_FALSE(IsSafeTicAreaTag(""));
  EXPECT_FALSE(IsSafeTicAreaTag("."));
  EXPECT_FALSE(IsSafeTicAreaTag(".."));
  EXPECT_FALSE(IsSafeTicAreaTag(".hidden"));
  EXPECT_FALSE(IsSafeTicAreaTag("foo."));
  EXPECT_FALSE(IsSafeTicAreaTag("../foo"));
  EXPECT_FALSE(IsSafeTicAreaTag("..\\foo"));
  EXPECT_FALSE(IsSafeTicAreaTag("a/b"));
  EXPECT_FALSE(IsSafeTicAreaTag("a\\b"));
  EXPECT_FALSE(IsSafeTicAreaTag("/etc"));
  EXPECT_FALSE(IsSafeTicAreaTag("C:foo"));
  EXPECT_FALSE(IsSafeTicAreaTag("a b"));
  EXPECT_FALSE(IsSafeTicAreaTag("a*b"));
  EXPECT_FALSE(IsSafeTicAreaTag(std::string("a\tb")));
  EXPECT_FALSE(IsSafeTicAreaTag(std::string("a\0b", 3)));
  EXPECT_FALSE(IsSafeTicAreaTag("NUL"));
  EXPECT_FALSE(IsSafeTicAreaTag("com1"));
  EXPECT_FALSE(IsSafeTicAreaTag(std::string(61, 'A')));
}

TEST_F(TicAutoAddTest, AutoAdd_CreatesDirFolderAndAreaTag) {
  auto s = EnabledSettings();
  s.conf = "A";
  const auto t = MakeTic("DOORS", "  Door Programs  ");
  const auto o = AutoAddFileAreaForTic(*dirs_, t, net_, data_, s);
  ASSERT_TRUE(o.has_value());
  const auto& d = o.value();
  EXPECT_EQ(d.name, "Door Programs");
  EXPECT_EQ(d.filename, "doors");
  EXPECT_EQ(d.acs, "user.sl >= 10");
  EXPECT_EQ(d.maxfiles, 500);
  EXPECT_EQ(d.conf.to_string(), "A");
  ASSERT_EQ(d.area_tags.size(), 1u);
  EXPECT_EQ(d.area_tags.front().area_tag, "DOORS");
  EXPECT_TRUE(d.area_tags.front().net_uuid == net_.uuid);
  EXPECT_TRUE(File::is_directory(dloads_ / "tic" / "doors"));
  EXPECT_EQ(File::EnsureTrailingSlash(dloads_ / "tic" / "doors"), d.path);

  // Saved to dirs.json, and the tag is found by FindFileAreaForTic.
  Dirs reloaded(data_, 0);
  ASSERT_TRUE(reloaded.Load());
  ASSERT_EQ(reloaded.size(), 1);
  const auto found = FindFileAreaForTic(reloaded, t, net_);
  ASSERT_TRUE(found.has_value());
  EXPECT_EQ(found.value().filename, "doors");
  EXPECT_EQ(dirs_->size(), 1);
}

TEST_F(TicAutoAddTest, AutoAdd_FallsBackToAreaWhenNoAreaDesc) {
  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("FIDONEWS"), net_, data_, EnabledSettings());
  ASSERT_TRUE(o.has_value());
  EXPECT_EQ(o.value().name, "FIDONEWS");
  EXPECT_TRUE(o.value().conf.empty());
}

TEST_F(TicAutoAddTest, AutoAdd_TruncatesLongName) {
  const auto o = AutoAddFileAreaForTic(
      *dirs_, MakeTic("LONG", std::string(60, 'x')), net_, data_, EnabledSettings());
  ASSERT_TRUE(o.has_value());
  EXPECT_EQ(o.value().name.size(), 40u);
}

TEST_F(TicAutoAddTest, TicAreaTagToDirFilename) {
  EXPECT_EQ(TicAreaTagToDirFilename("DOORS"), "doors");
  EXPECT_EQ(TicAreaTagToDirFilename("FSX_INFO"), "fsx_info");
  EXPECT_EQ(TicAreaTagToDirFilename("WWIV.5"), "wwiv5");
  EXPECT_EQ(TicAreaTagToDirFilename("LONGTAGXYZ"), "longtagx");
}

TEST_F(TicAutoAddTest, AutoAdd_ReusesExistingDirWithSameFilename) {
  const auto existing_path = File::EnsureTrailingSlash(dloads_ / "mydoors");
  directory_t existing{};
  existing.name = "My Door Files";
  existing.filename = "DOORS";  // Case-insensitive match.
  existing.path = existing_path;
  existing.acs = "user.sl >= 50";
  dirs_->insert(0, existing);
  ASSERT_TRUE(dirs_->Save());
  // existing.path does not exist on disk yet; it should be created.

  const auto t = MakeTic("DOORS", "Door Programs");
  const auto o = AutoAddFileAreaForTic(*dirs_, t, net_, data_, EnabledSettings());
  ASSERT_TRUE(o.has_value());
  EXPECT_EQ(o.value().filename, "DOORS");
  // Existing name and path are preserved.
  EXPECT_EQ(o.value().name, "My Door Files");
  EXPECT_EQ(o.value().path, existing_path);
  EXPECT_EQ(o.value().acs, "user.sl >= 50");
  ASSERT_EQ(o.value().area_tags.size(), 1u);
  EXPECT_EQ(o.value().area_tags.front().area_tag, "DOORS");
  EXPECT_TRUE(o.value().area_tags.front().net_uuid == net_.uuid);
  EXPECT_TRUE(File::is_directory(dloads_ / "mydoors"));
  EXPECT_FALSE(std::filesystem::exists(dloads_ / "tic" / "doors"));

  // No duplicate directory, and the tag is saved so FindFileAreaForTic finds it.
  EXPECT_EQ(dirs_->size(), 1);
  Dirs reloaded(data_, 0);
  ASSERT_TRUE(reloaded.Load());
  ASSERT_EQ(reloaded.size(), 1);
  const auto found = FindFileAreaForTic(reloaded, t, net_);
  ASSERT_TRUE(found.has_value());
  EXPECT_EQ(found.value().filename, "DOORS");

  // Reusing again does not attach the tag twice.
  const auto o2 = AutoAddFileAreaForTic(*dirs_, t, net_, data_, EnabledSettings());
  ASSERT_TRUE(o2.has_value());
  EXPECT_EQ(o2.value().area_tags.size(), 1u);
  EXPECT_EQ(dirs_->size(), 1);
}

TEST_F(TicAutoAddTest, AutoAdd_ReusesExistingDirKeepsOtherAreaTags) {
  directory_t existing{};
  existing.name = "News";
  existing.filename = "fidonews";
  existing.path = File::EnsureTrailingSlash(dloads_ / "news");
  dir_area_t other;
  other.area_tag = "OTHERNET_NEWS";
  other.net_uuid = net_.uuid;
  existing.area_tags.push_back(other);
  dirs_->insert(0, existing);
  ASSERT_TRUE(dirs_->Save());

  const auto o =
      AutoAddFileAreaForTic(*dirs_, MakeTic("FIDONEWS"), net_, data_, EnabledSettings());
  ASSERT_TRUE(o.has_value());
  ASSERT_EQ(o.value().area_tags.size(), 2u);
  EXPECT_EQ(o.value().area_tags[0].area_tag, "OTHERNET_NEWS");
  EXPECT_EQ(o.value().area_tags[1].area_tag, "FIDONEWS");
  EXPECT_EQ(dirs_->size(), 1);
}

TEST_F(TicAutoAddTest, AutoAdd_PathCollision) {
  directory_t existing{};
  existing.filename = "other";
  existing.path = File::EnsureTrailingSlash(dloads_ / "tic" / "doors");
  dirs_->insert(0, existing);
  ASSERT_TRUE(dirs_->Save());

  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS"), net_, data_, EnabledSettings());
  ASSERT_TRUE(o.has_value());
  EXPECT_EQ(o.value().path, File::EnsureTrailingSlash(dloads_ / "tic" / "doors_2"));
  EXPECT_TRUE(File::is_directory(dloads_ / "tic" / "doors_2"));
}

TEST_F(TicAutoAddTest, AutoAdd_RejectsUnsafeTags) {
  const auto s = EnabledSettings();
  for (const auto& tag : {"", "..", "../evil", "..\\evil", "/abs", "a/b", "C:x", ".hid"}) {
    const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic(tag), net_, data_, s);
    EXPECT_FALSE(o.has_value()) << tag;
  }
  EXPECT_EQ(dirs_->size(), 0);
  EXPECT_FALSE(std::filesystem::exists(dloads_ / "tic"));
  EXPECT_FALSE(std::filesystem::exists(helper_.TempDir() / "evil"));
}

TEST_F(TicAutoAddTest, AutoAdd_DisabledDoesNothing) {
  auto s = EnabledSettings();
  s.enabled = false;
  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS"), net_, data_, s);
  EXPECT_FALSE(o.has_value());
  EXPECT_EQ(dirs_->size(), 0);
}

TEST_F(TicAutoAddTest, AutoAdd_RespectsMaxDirs) {
  auto s = EnabledSettings();
  s.max_dirs = 1;
  ASSERT_TRUE(AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS"), net_, data_, s).has_value());
  EXPECT_FALSE(AutoAddFileAreaForTic(*dirs_, MakeTic("FIDONEWS"), net_, data_, s).has_value());
  EXPECT_EQ(dirs_->size(), 1);
}

TEST_F(TicAutoAddTest, AutoAdd_PathIsAFile) {
  helper_.Mkdir("dloads/tic");
  helper_.CreateTempFile("dloads/tic/doors", "not a directory");
  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS"), net_, data_, EnabledSettings());
  EXPECT_FALSE(o.has_value());
  EXPECT_EQ(dirs_->size(), 0);
}

TEST_F(TicAutoAddTest, ParseFileboneNa) {
  const std::vector<std::string> lines{
      "% FILEBONE.NA comment",
      "# another comment",
      "; semicolon comment",
      "",
      "Group DOORS Door Programs",
      "Area DOORS 0 ! Door Programs and Utilities",
      "area fidonews 10 * FidoNews and fidonet.policies",
      "BACKBONE Plain Two Column Description",
      "Area NODESC 0 !",
      "ONLYTAG",
  };
  const auto m = ParseFileboneNa(lines);
  ASSERT_EQ(m.count("doors"), 1u);
  EXPECT_EQ(m.at("doors"), "Door Programs and Utilities");
  ASSERT_EQ(m.count("fidonews"), 1u);
  EXPECT_EQ(m.at("fidonews"), "FidoNews and fidonet.policies");
  ASSERT_EQ(m.count("backbone"), 1u);
  EXPECT_EQ(m.at("backbone"), "Plain Two Column Description");
  EXPECT_EQ(m.count("nodesc"), 0u);
  EXPECT_EQ(m.count("onlytag"), 0u);
  EXPECT_EQ(m.count("group"), 0u);
}

TEST_F(TicAutoAddTest, Settings_LoadsFileboneNaUpperCaseFile) {
  WriteIni("[tic]\nauto_add = true\n");
  helper_.CreateTempFile("net/FILEBONE.NA", "Area DOORS 0 ! Door Programs\n");
  const auto s = LoadTicAutoAddSettings(config_, net_);
  ASSERT_TRUE(s.enabled);
  ASSERT_EQ(s.area_descriptions.count("doors"), 1u);
  EXPECT_EQ(s.area_descriptions.at("doors"), "Door Programs");
}

TEST_F(TicAutoAddTest, Settings_FileboneNaKey) {
  WriteIni("[tic]\nauto_add = true\nfilebone_na = custom.na\n");
  helper_.CreateTempFile("net/custom.na", "FIDONEWS Fidonews Custom\n");
  helper_.CreateTempFile("net/filebone.na", "FIDONEWS Should Not Be Used\n");
  const auto s = LoadTicAutoAddSettings(config_, net_);
  ASSERT_EQ(s.area_descriptions.count("fidonews"), 1u);
  EXPECT_EQ(s.area_descriptions.at("fidonews"), "Fidonews Custom");
}

TEST_F(TicAutoAddTest, AutoAdd_NameFromFileboneNa) {
  auto s = EnabledSettings();
  s.area_descriptions["doors"] = "Door Programs from Filebone";
  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS", "TIC AreaDesc"), net_, data_, s);
  ASSERT_TRUE(o.has_value());
  EXPECT_EQ(o.value().name, "Door Programs from Filebone");
  EXPECT_EQ(o.value().filename, "doors");

  // Case-insensitive tag match, and fallback to AreaDesc, then TAG.
  s.area_descriptions["fidonews"] = "Fidonews from Filebone";
  const auto o2 = AutoAddFileAreaForTic(*dirs_, MakeTic("FidoNews", "TIC AreaDesc"), net_, data_, s);
  ASSERT_TRUE(o2.has_value());
  EXPECT_EQ(o2.value().name, "Fidonews from Filebone");
  const auto o3 = AutoAddFileAreaForTic(*dirs_, MakeTic("NODELIST", "Node Lists"), net_, data_, s);
  ASSERT_TRUE(o3.has_value());
  EXPECT_EQ(o3.value().name, "Node Lists");
  const auto o4 = AutoAddFileAreaForTic(*dirs_, MakeTic("WEATHER"), net_, data_, s);
  ASSERT_TRUE(o4.has_value());
  EXPECT_EQ(o4.value().name, "WEATHER");
}

TEST_F(TicAutoAddTest, AutoAdd_MultipleTicsSameTagCreateOnce) {
  const auto s = EnabledSettings();
  for (const auto& tag : {"DOORS", "DOORS", "FIDONEWS", "doors"}) {
    const auto t = MakeTic(tag);
    auto od = FindFileAreaForTic(*dirs_, t, net_);
    if (!od) {
      od = AutoAddFileAreaForTic(*dirs_, t, net_, data_, s);
    }
    ASSERT_TRUE(od.has_value()) << tag;
  }
  EXPECT_EQ(dirs_->size(), 2);
  Dirs reloaded(data_, 0);
  ASSERT_TRUE(reloaded.Load());
  EXPECT_EQ(reloaded.size(), 2);
}

TEST_F(TicAutoAddTest, AutoAdd_TruncatedTagsDoNotCollide) {
  const auto s = EnabledSettings();
  const auto o1 = AutoAddFileAreaForTic(*dirs_, MakeTic("FSX_MYSTIC", "Mystic"), net_, data_, s);
  ASSERT_TRUE(o1.has_value());
  EXPECT_EQ(o1.value().filename, "fsx_myst");

  // Shares the first 8 characters with FSX_MYSTIC, so it must NOT reuse fsx_myst.
  const auto o2 = AutoAddFileAreaForTic(*dirs_, MakeTic("FSX_MYSTERY", "Mystery"), net_, data_, s);
  ASSERT_TRUE(o2.has_value());
  EXPECT_EQ(o2.value().filename, "fsx_mys1");
  EXPECT_EQ(o2.value().name, "Mystery");
  EXPECT_EQ(dirs_->size(), 2);

  // Dot-stripped tag also does not reuse an existing directory with that filename.
  directory_t existing{};
  existing.name = "Manual WWIV5";
  existing.filename = "wwiv5";
  existing.path = File::EnsureTrailingSlash(dloads_ / "manual_wwiv5");
  dirs_->insert(dirs_->size(), existing);
  ASSERT_TRUE(dirs_->Save());

  const auto o3 = AutoAddFileAreaForTic(*dirs_, MakeTic("WWIV.5", "WWIV 5 Files"), net_, data_, s);
  ASSERT_TRUE(o3.has_value());
  EXPECT_EQ(o3.value().filename, "wwiv51");
  EXPECT_EQ(dirs_->size(), 4);
}

TEST_F(TicAutoAddTest, AutoAdd_ReuseFailureLeavesDirsUnchanged) {
  helper_.Mkdir("dloads");
  // Place a regular file where the existing directory's path points so ensure_directory fails.
  const auto bad_path = helper_.CreateTempFile("dloads/blocked", "not a dir");
  directory_t existing{};
  existing.name = "Blocked Doors";
  existing.filename = "doors";
  existing.path = bad_path.string();
  dirs_->insert(0, existing);
  ASSERT_TRUE(dirs_->Save());

  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS"), net_, data_, EnabledSettings());
  EXPECT_FALSE(o.has_value());
  ASSERT_EQ(dirs_->size(), 1);
  EXPECT_TRUE(dirs_->dir(0).area_tags.empty());

  Dirs reloaded(data_, 0);
  ASSERT_TRUE(reloaded.Load());
  ASSERT_EQ(reloaded.size(), 1);
  EXPECT_TRUE(reloaded.dir(0).area_tags.empty());
}

TEST_F(TicAutoAddTest, AutoAdd_ReloadsDirsUnderLockPreservingConcurrentAdd) {
  const auto s = EnabledSettings();
  // Simulate another networkt process adding a directory to dirs.json on disk
  // after this process loaded dirs_.
  {
    Dirs other(data_, 0);
    ASSERT_TRUE(other.Load());
    directory_t d{};
    d.name = "Other Net Dir";
    d.filename = "othernet";
    d.path = File::EnsureTrailingSlash(dloads_ / "othernet");
    other.insert(0, d);
    ASSERT_TRUE(other.Save());
  }
  ASSERT_EQ(dirs_->size(), 0);

  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS"), net_, data_, s);
  ASSERT_TRUE(o.has_value());
  EXPECT_EQ(dirs_->size(), 2);

  Dirs reloaded(data_, 0);
  ASSERT_TRUE(reloaded.Load());
  ASSERT_EQ(reloaded.size(), 2);
  EXPECT_EQ(reloaded.dir(0).filename, "othernet");
  EXPECT_EQ(reloaded.dir(1).filename, "doors");
}

TEST_F(TicAutoAddTest, AutoAdd_FailsWhenDirsJsonCorruptWithoutOverwriting) {
  const auto dirs_json = wwiv::core::FilePath(data_, DIRS_JSON);
  helper_.CreateTempFile("data/dirs.json", "{corrupt");

  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS"), net_, data_, EnabledSettings());
  EXPECT_FALSE(o.has_value());
  EXPECT_EQ(helper_.ReadFile(dirs_json), "{corrupt");
}

TEST_F(TicAutoAddTest, AutoAdd_FailsWhenDirsLockHeld) {
  const auto lock = SemaphoreFile::try_acquire(wwiv::core::FilePath(data_, "dirs.lck"), "other",
                                               std::chrono::seconds(1));
  auto s = EnabledSettings();
  s.lock_timeout = std::chrono::milliseconds(50);

  const auto o = AutoAddFileAreaForTic(*dirs_, MakeTic("DOORS"), net_, data_, s);
  EXPECT_FALSE(o.has_value());
  EXPECT_EQ(dirs_->size(), 0);
}
