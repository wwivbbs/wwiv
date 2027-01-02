// Tests for the subs and dirs a user can see, with and without conferences.
#include "bbs/application.h"
#include "bbs/bbs_helper.h"
#include "bbs/conf.h"
#include "bbs/confutil.h"
#include "sdk/conf/conf.h"
#include "sdk/files/dirs.h"
#include "sdk/subxtr.h"
#include "sdk/user.h"
#include <string>
#include <vector>

#include "gtest/gtest.h"

using namespace wwiv::sdk;
using namespace wwiv::sdk::files;

namespace {

subboard_t make_sub(const std::string& filename, const std::string& conf) {
  subboard_t s{};
  s.name = filename;
  s.filename = filename;
  s.read_acs = "";
  s.post_acs = "";
  s.maxmsgs = 50;
  s.storage_type = 2;
  s.conf.from_string(conf);
  return s;
}

conference_t make_conf(char key, const std::string& name) {
  conference_t c{};
  c.key = wwiv::sdk::key_t(key);
  c.conf_name = name;
  return c;
}

directory_t make_dir(const std::string& filename, const std::string& conf) {
  directory_t d{};
  d.name = filename;
  d.filename = filename;
  d.path = "/tmp/" + filename + "/";
  d.acs = "";
  d.maxfiles = 500;
  d.conf.from_string(conf);
  return d;
}

class ConfUtilTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    a()->init_status_and_instances_for_test();
    a()->user()->sl(100);
    a()->user()->dsl(100);
    a()->reset_effective_sl();
  }

  // Writes the subs, dirs, and conferences, then loads them as the BBS does.
  void Load(const std::vector<subboard_t>& subs, const std::vector<directory_t>& dirs,
            const std::vector<conference_t>& sub_confs,
            const std::vector<conference_t>& dir_confs) {
    {
      Subs s(a()->config()->datadir(), {}, 0);
      for (const auto& sub : subs) {
        s.add(sub);
      }
      ASSERT_TRUE(s.Save());
    }
    {
      Dirs d(a()->config()->datadir(), 0);
      d.set_dirs(dirs);
      ASSERT_TRUE(d.Save());
    }
    a()->init_file_areas_for_test();
    a()->init_message_areas_for_test();
    a()->init_conferences_for_test();
    for (const auto& c : sub_confs) {
      a()->all_confs().subs_conf().add(c);
    }
    for (const auto& c : dir_confs) {
      a()->all_confs().dirs_conf().add(c);
    }
    if (!sub_confs.empty() || !dir_confs.empty()) {
      ASSERT_TRUE(a()->all_confs().Save());
      a()->init_conferences_for_test();
    }
  }

  void SetConferencing(bool on) {
    if (on) {
      a()->user()->set_flag(User::conference);
    } else {
      a()->user()->clear_flag(User::conference);
    }
  }

  std::vector<std::string> VisibleSubs() const {
    std::vector<std::string> out;
    for (const auto& u : a()->usub) {
      out.push_back(a()->subs().subs().at(u.subnum).filename);
    }
    return out;
  }

  std::vector<std::string> VisibleDirs() const {
    std::vector<std::string> out;
    for (const auto& u : a()->udir) {
      out.push_back(a()->dirs().dirs().at(u.subnum).filename);
    }
    return out;
  }

  BbsHelper helper;
};

const std::vector<subboard_t> kUntaggedSubs = {make_sub("general", ""), make_sub("tech", "")};
const std::vector<directory_t> kUntaggedDirs = {make_dir("sysop", ""), make_dir("doors", "")};

// (a) No conferences defined, conferencing on: untagged subs and dirs are visible,
// including after the conference lists are rebuilt again.
TEST_F(ConfUtilTest, NoConferences_ConferencingOn_UntaggedVisible) {
  Load(kUntaggedSubs, kUntaggedDirs, {}, {});
  SetConferencing(true);

  changedsl();
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"general", "tech"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"sysop", "doors"}));

  // Rebuild again, as happens at logon and when the SL changes.
  changedsl();
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"general", "tech"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"sysop", "doors"}));

  // Selecting the placeholder conference, as logon does, keeps them visible.
  setuconf(ConferenceType::CONF_SUBS, 0, -1);
  setuconf(ConferenceType::CONF_DIRS, 0, -1);
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"general", "tech"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"sysop", "doors"}));

  // The placeholder is shown, but no conference is added to the definitions.
  ASSERT_EQ(1u, a()->uconfsub.size());
  EXPECT_EQ("General", a()->uconfsub.front().conf_name);
  ASSERT_EQ(1u, a()->uconfdir.size());
  EXPECT_EQ("General", a()->uconfdir.front().conf_name);
  EXPECT_TRUE(a()->all_confs().subs_conf().empty());
  EXPECT_TRUE(a()->all_confs().dirs_conf().empty());
}

// (b) No conferences defined, conferencing off: same result.
TEST_F(ConfUtilTest, NoConferences_ConferencingOff_UntaggedVisible) {
  Load(kUntaggedSubs, kUntaggedDirs, {}, {});
  SetConferencing(false);

  changedsl();
  changedsl();
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"general", "tech"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"sysop", "doors"}));
}

// With no conferences defined, a sub tagged only with the old placeholder 'A'
// stays visible, and one tagged with another conference stays hidden.
TEST_F(ConfUtilTest, NoConferences_TaggedSubsKeepEarlierBehavior) {
  Load({make_sub("plain", ""), make_sub("taggeda", "A"), make_sub("taggedb", "B")},
       {make_dir("plain", ""), make_dir("taggeda", "A"), make_dir("taggedb", "B")}, {}, {});
  for (const auto on : {true, false}) {
    SetConferencing(on);
    changedsl();
    changedsl();
    EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"plain", "taggeda"})) << "conferencing " << on;
    EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"plain", "taggeda"})) << "conferencing " << on;
  }
}

// Access checks still apply when no conferences are defined.
TEST_F(ConfUtilTest, NoConferences_ReadAcsStillEnforced) {
  auto restricted = make_sub("secret", "");
  restricted.read_acs = "user.sl >= 200";
  auto restricted_dir = make_dir("secret", "");
  restricted_dir.acs = "user.sl >= 200";
  Load({make_sub("general", ""), restricted}, {make_dir("sysop", ""), restricted_dir}, {}, {});
  SetConferencing(true);

  changedsl();
  changedsl();
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"general"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"sysop"}));
}

// (c) Conferences defined: only the subs and dirs in the current conference
// are visible when conferencing is on, and untagged ones are not included.
TEST_F(ConfUtilTest, ConferencesDefined_OnlyCurrentConferenceVisible) {
  Load({make_sub("general", "A"), make_sub("tech", "B"), make_sub("untagged", "")},
       {make_dir("sysop", "A"), make_dir("doors", "B"), make_dir("untagged", "")},
       {make_conf('A', "General"), make_conf('B', "Tech")},
       {make_conf('A', "General"), make_conf('B', "Files")});
  ASSERT_EQ(2, a()->all_confs().subs_conf().size());
  SetConferencing(true);

  changedsl();
  changedsl();
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"general"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"sysop"}));

  setuconf(ConferenceType::CONF_SUBS, 1, -1);
  setuconf(ConferenceType::CONF_DIRS, 1, -1);
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"tech"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"doors"}));
}

// (c) Conferences defined, conferencing off: every accessible sub and dir is
// visible, including untagged ones, as before.
TEST_F(ConfUtilTest, ConferencesDefined_ConferencingOff_AllVisible) {
  Load({make_sub("general", "A"), make_sub("tech", "B"), make_sub("untagged", "")},
       {make_dir("sysop", "A"), make_dir("doors", "B"), make_dir("untagged", "")},
       {make_conf('A', "General"), make_conf('B', "Tech")},
       {make_conf('A', "General"), make_conf('B', "Files")});
  SetConferencing(false);

  changedsl();
  changedsl();
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"general", "tech", "untagged"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"sysop", "doors", "untagged"}));
}

// Inserting B as the first conference keeps subs and dirs tagged A reachable
// by saving a real conference A / "General" with no ACS restriction.
TEST_F(ConfUtilTest, InsertFirstConference_KeepsSubsAndDirsTaggedA) {
  Load({make_sub("taggeda", "A"), make_sub("taggedb", "B"), make_sub("plain", "")},
       {make_dir("dira", "A"), make_dir("dirb", "B"), make_dir("plain", "")}, {}, {});
  ASSERT_TRUE(a()->all_confs().subs_conf().empty());
  ASSERT_TRUE(a()->all_confs().dirs_conf().empty());
  SetConferencing(true);
  changedsl();

  add_new_conf(a()->all_confs().subs_conf(), 'B');
  // The message and file conferences are separate.
  EXPECT_TRUE(a()->all_confs().dirs_conf().empty());
  add_new_conf(a()->all_confs().dirs_conf(), 'B');

  // Reload to check what was saved to conference.json.
  a()->init_conferences_for_test();
  for (const auto* conf : {&a()->all_confs().subs_conf(), &a()->all_confs().dirs_conf()}) {
    EXPECT_EQ("AB", conf->keys_string());
    const auto general = conf->try_conf('A');
    EXPECT_TRUE(general.has_value());
    if (general) {
      EXPECT_EQ("General", general->conf_name);
      EXPECT_EQ("", general->acs);
    }
    const auto b = conf->try_conf('B');
    EXPECT_TRUE(b.has_value());
    if (b) {
      EXPECT_EQ("Conference B", b->conf_name);
    }
  }

  SetConferencing(true);
  changedsl();
  setuconf(a()->all_confs().subs_conf(), 'A', -1);
  setuconf(a()->all_confs().dirs_conf(), 'A', -1);
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"taggeda"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"dira"}));

  setuconf(a()->all_confs().subs_conf(), 'B', -1);
  setuconf(a()->all_confs().dirs_conf(), 'B', -1);
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"taggedb"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"dirb"}));

  SetConferencing(false);
  changedsl();
  EXPECT_EQ(VisibleSubs(), (std::vector<std::string>{"taggeda", "taggedb", "plain"}));
  EXPECT_EQ(VisibleDirs(), (std::vector<std::string>{"dira", "dirb", "plain"}));
}

// Each list looks only at its own tags: here only a dir is tagged A, then
// only a sub is tagged A.
TEST_F(ConfUtilTest, InsertFirstConference_ChecksOnlyItsOwnType) {
  Load({make_sub("plain", ""), make_sub("taggedb", "B")}, {make_dir("dira", "A")}, {}, {});
  add_new_conf(a()->all_confs().subs_conf(), 'B');
  add_new_conf(a()->all_confs().dirs_conf(), 'B');
  EXPECT_EQ("B", a()->all_confs().subs_conf().keys_string());
  EXPECT_EQ("AB", a()->all_confs().dirs_conf().keys_string());

  a()->all_confs().subs_conf().erase('B');
  a()->all_confs().dirs_conf().erase('A');
  a()->all_confs().dirs_conf().erase('B');
  ASSERT_TRUE(a()->all_confs().Save());
  Load({make_sub("taggeda", "A")}, {make_dir("plain", "")}, {}, {});
  ASSERT_TRUE(a()->all_confs().subs_conf().empty());
  ASSERT_TRUE(a()->all_confs().dirs_conf().empty());
  add_new_conf(a()->all_confs().subs_conf(), 'C');
  add_new_conf(a()->all_confs().dirs_conf(), 'C');
  EXPECT_EQ("AC", a()->all_confs().subs_conf().keys_string());
  EXPECT_EQ("C", a()->all_confs().dirs_conf().keys_string());
}

// Inserting A itself creates only the conference the sysop asked for.
TEST_F(ConfUtilTest, InsertFirstConference_KeyA_AddsOnlyA) {
  Load({make_sub("taggeda", "A")}, {make_dir("dira", "A")}, {}, {});
  add_new_conf(a()->all_confs().subs_conf(), 'A');
  add_new_conf(a()->all_confs().dirs_conf(), 'A');
  for (const auto* conf : {&a()->all_confs().subs_conf(), &a()->all_confs().dirs_conf()}) {
    EXPECT_EQ("A", conf->keys_string());
    const auto c = conf->try_conf('A');
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ("Conference A", c->conf_name);
  }
}

// Once conferences exist, inserting another one does not add A.
TEST_F(ConfUtilTest, InsertConference_ExistingConferences_DoesNotAddA) {
  Load({make_sub("taggeda", "A")}, {make_dir("dira", "A")}, {make_conf('B', "Tech")},
       {make_conf('B', "Files")});
  add_new_conf(a()->all_confs().subs_conf(), 'C');
  add_new_conf(a()->all_confs().dirs_conf(), 'C');
  EXPECT_EQ("BC", a()->all_confs().subs_conf().keys_string());
  EXPECT_EQ("BC", a()->all_confs().dirs_conf().keys_string());
}

} // namespace
