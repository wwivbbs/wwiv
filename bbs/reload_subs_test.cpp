// Tests for Application::maybe_reload_subs().
#include "bbs/application.h"
#include "bbs/bbs_helper.h"
#include "core/textfile.h"
#include "sdk/filenames.h"
#include "sdk/subxtr.h"
#include <filesystem>
#include <string>
#include <vector>

#include "gtest/gtest.h"

using namespace wwiv::core;
using namespace wwiv::sdk;

namespace {

subboard_t make_sub(const std::string& filename) {
  subboard_t s{};
  s.name = filename;
  s.filename = filename;
  s.read_acs = "";
  s.post_acs = "";
  s.maxmsgs = 50;
  s.storage_type = 2;
  return s;
}

class ReloadSubsTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    a()->init_status_and_instances_for_test();
    a()->init_file_areas_for_test();
    a()->config()->max_subs(64);
    subs_path_ = FilePath(a()->config()->datadir(), SUBS_JSON);
    WriteSubs({"general", "tech"});
    a()->init_message_areas_for_test();
    a()->init_conferences_for_test();
  }

  void WriteSubs(const std::vector<std::string>& names) {
    Subs subs(a()->config()->datadir(), {}, 0);
    for (const auto& n : names) {
      subs.add(make_sub(n));
    }
    ASSERT_TRUE(subs.Save());
    BumpMTime();
  }

  // Make sure the modification time differs from the previous write even when
  // both happen within the same clock tick.
  void BumpMTime() {
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(subs_path_, ec);
    std::filesystem::last_write_time(subs_path_, t + std::chrono::seconds(++bumps_), ec);
  }

  bool InUsub(const std::string& filename) const {
    for (const auto& u : a()->usub) {
      if (u.subnum >= 0 && a()->subs().subs().at(u.subnum).filename == filename) {
        return true;
      }
    }
    return false;
  }

  BbsHelper helper;
  std::filesystem::path subs_path_;
  int bumps_{0};
};

TEST_F(ReloadSubsTest, UnchangedFile_IsNoOp) {
  ASSERT_EQ(2u, a()->subs().subs().size());
  EXPECT_FALSE(a()->maybe_reload_subs());
  EXPECT_EQ(2u, a()->subs().subs().size());
}

TEST_F(ReloadSubsTest, AppendedSub_IsReloadedAndVisible) {
  ASSERT_EQ(2u, a()->subs().subs().size());
  WriteSubs({"general", "tech", "moscowtimes"});

  EXPECT_TRUE(a()->maybe_reload_subs());
  ASSERT_EQ(3u, a()->subs().subs().size());
  EXPECT_EQ("moscowtimes", a()->subs().subs().at(2).filename);
  EXPECT_TRUE(InUsub("moscowtimes"));

  // Already loaded; the next check is a no-op.
  EXPECT_FALSE(a()->maybe_reload_subs());
}

TEST_F(ReloadSubsTest, CurrentSub_IsPreserved) {
  WriteSubs({"general", "tech", "extra"});
  ASSERT_TRUE(a()->maybe_reload_subs());
  // Select "tech", which is usub index 1.
  a()->set_current_user_sub_num(1);
  ASSERT_EQ("tech", a()->subs().subs().at(a()->current_user_sub().subnum).filename);

  WriteSubs({"general", "tech", "extra", "another"});
  EXPECT_TRUE(a()->maybe_reload_subs());
  EXPECT_EQ("tech", a()->subs().subs().at(a()->current_user_sub().subnum).filename);
}

TEST_F(ReloadSubsTest, CurrentSubDeletedAtEnd_IsClamped) {
  WriteSubs({"general", "tech", "extra"});
  ASSERT_TRUE(a()->maybe_reload_subs());
  a()->set_current_user_sub_num(2);
  ASSERT_EQ("extra", a()->subs().subs().at(a()->current_user_sub().subnum).filename);

  WriteSubs({"general", "tech"});
  EXPECT_TRUE(a()->maybe_reload_subs());
  ASSERT_EQ(2u, a()->subs().subs().size());
  EXPECT_LT(a()->current_user_sub_num(), a()->usub.size());
  EXPECT_EQ("general", a()->subs().subs().at(a()->current_user_sub().subnum).filename);
}

TEST_F(ReloadSubsTest, CorruptFile_KeepsExistingSubs) {
  {
    TextFile f(subs_path_, "w");
    ASSERT_TRUE(f.IsOpen());
    f.Write("{ this is not valid json");
  }
  BumpMTime();

  EXPECT_FALSE(a()->maybe_reload_subs());
  ASSERT_EQ(2u, a()->subs().subs().size());
  EXPECT_EQ("general", a()->subs().subs().at(0).filename);
  EXPECT_EQ("tech", a()->subs().subs().at(1).filename);

  // Once the file is complete again, the next check reloads it.
  WriteSubs({"general", "tech", "politics"});
  EXPECT_TRUE(a()->maybe_reload_subs());
  EXPECT_EQ(3u, a()->subs().subs().size());
}

TEST_F(ReloadSubsTest, ReorderedSubs_AreNotReloadedDuringSession) {
  WriteSubs({"tech", "general"});
  EXPECT_FALSE(a()->maybe_reload_subs());
  ASSERT_EQ(2u, a()->subs().subs().size());
  EXPECT_EQ("general", a()->subs().subs().at(0).filename);
}

TEST_F(ReloadSubsTest, Reload_KeepsTheSameSubsObject) {
  const auto* before = &a()->subs();
  WriteSubs({"general", "tech", "moscowtimes"});
  EXPECT_TRUE(a()->maybe_reload_subs());
  // all_confs_ holds a reference to this object, so it must not be replaced.
  EXPECT_EQ(before, &a()->subs());
  EXPECT_EQ(3u, a()->subs().subs().size());
}

TEST_F(ReloadSubsTest, EmptyUsub_ReloadsWithoutError) {
  a()->usub.clear();
  ASSERT_EQ(-1, a()->current_user_sub().subnum);
  WriteSubs({"general", "tech", "politics"});
  EXPECT_TRUE(a()->maybe_reload_subs());
  EXPECT_EQ(3u, a()->subs().subs().size());
  EXPECT_TRUE(InUsub("politics"));
}

TEST_F(ReloadSubsTest, EmptyList_KeepsExistingSubs) {
  {
    TextFile f(subs_path_, "w");
    ASSERT_TRUE(f.IsOpen());
    f.Write("{\n  \"version\": 1,\n  \"subs\": []\n}\n");
  }
  BumpMTime();
  EXPECT_FALSE(a()->maybe_reload_subs());
  ASSERT_EQ(2u, a()->subs().subs().size());
  EXPECT_EQ("general", a()->subs().subs().at(0).filename);

  WriteSubs({"general", "tech", "weather"});
  EXPECT_TRUE(a()->maybe_reload_subs());
  EXPECT_EQ(3u, a()->subs().subs().size());
}

TEST_F(ReloadSubsTest, CorruptFile_IsNotRetriedUntilItChanges) {
  {
    TextFile f(subs_path_, "w");
    ASSERT_TRUE(f.IsOpen());
    f.Write("{ this is not valid json");
  }
  BumpMTime();
  EXPECT_FALSE(a()->maybe_reload_subs());
  // Same broken version: skipped without reading it again.
  EXPECT_FALSE(a()->maybe_reload_subs());
  EXPECT_EQ(2u, a()->subs().subs().size());
}

TEST_F(ReloadSubsTest, MoreSubsThanMaxSubs_AreNotReloaded) {
  a()->config()->max_subs(2);
  WriteSubs({"general", "tech", "third"});
  EXPECT_FALSE(a()->maybe_reload_subs());
  EXPECT_EQ(2u, a()->subs().subs().size());
}

} // namespace
