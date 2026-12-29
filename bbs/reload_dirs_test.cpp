// Tests for Application::reload_dirs().
#include "bbs/application.h"
#include "bbs/bbs_helper.h"
#include "core/textfile.h"
#include "sdk/filenames.h"
#include "sdk/files/dirs.h"
#include <string>
#include <vector>

#include "gtest/gtest.h"

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::files;

namespace {

directory_t make_dir(const std::string& filename, const std::string& name) {
  directory_t d{};
  d.name = name;
  d.filename = filename;
  d.path = "/tmp/" + filename + "/";
  d.acs = "user.sl >= 10";
  d.maxfiles = 500;
  return d;
}

class ReloadDirsTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    a()->init_status_and_instances_for_test();
    a()->init_message_areas_for_test();
    a()->config()->max_dirs(64);
    WriteDirs({make_dir("sysop", "Sysop")});
    a()->init_file_areas_for_test();
    a()->init_conferences_for_test();
  }

  void WriteDirs(const std::vector<directory_t>& entries) {
    Dirs dirs(a()->config()->datadir(), 0);
    dirs.set_dirs(entries);
    ASSERT_TRUE(dirs.Save());
  }

  BbsHelper helper;
};

} // namespace

TEST_F(ReloadDirsTest, PicksUpExternalAdditionInPlace) {
  ASSERT_EQ(a()->dirs().size(), 1);
  const auto* dirs_ptr = &a()->dirs();

  // Simulate networkt adding a new file area to dirs.json on disk.
  WriteDirs({make_dir("sysop", "Sysop"), make_dir("doors", "Door Programs")});

  EXPECT_TRUE(a()->reload_dirs());
  // all_confs_ holds a reference to this Dirs object, so it must be updated in place.
  EXPECT_EQ(&a()->dirs(), dirs_ptr);
  ASSERT_EQ(a()->dirs().size(), 2);
  EXPECT_EQ(a()->dirs()[1].filename, "doors");
  EXPECT_EQ(a()->dirs()[1].name, "Door Programs");
}

TEST_F(ReloadDirsTest, CorruptDirsJsonKeepsCurrentDirs) {
  ASSERT_EQ(a()->dirs().size(), 1);
  TextFile f(FilePath(a()->config()->datadir(), DIRS_JSON), "wt");
  ASSERT_TRUE(f.IsOpen());
  f.Write("{truncated");
  f.Close();

  EXPECT_FALSE(a()->reload_dirs());
  ASSERT_EQ(a()->dirs().size(), 1);
  EXPECT_EQ(a()->dirs()[0].filename, "sysop");
}
