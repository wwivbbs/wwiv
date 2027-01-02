/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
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

#include "sdk/net/sub_subscribe.h"

#include "sdk/conf/conf.h"
#include "sdk/net/packets.h"
#include "sdk/qscan.h"
#include "sdk/sdk_helper.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace wwiv::sdk;
using namespace wwiv::sdk::net;

namespace {

void write_text(const std::filesystem::path& path, const std::string& text) {
  std::ofstream f(path, std::ios::binary);
  f << text;
}

subs_lst_entry_t entry(const std::string& stype, int16_t host = 2, int options = OPTION_AUTO) {
  subs_lst_entry_t e{};
  e.stype = stype;
  e.host = host;
  e.options = options;
  e.description = "Description of " + stype;
  e.category = 3;
  return e;
}

subscribe_selection_t select(const std::string& stype, int16_t host = 2,
                             int options = OPTION_AUTO) {
  return subscribe_selection_t{entry(stype, host, options), {}, {}};
}

class SubSubscribeTest : public ::testing::Test {
protected:
  void SetUp() override {
    networks.push_back(helper.CreateTestNetwork(network_type_t::wwivnet));
    auto other = networks.front();
    other.name = "OtherNET";
    other.dir = helper.CreatePath("othernet");
    networks.push_back(other);
    std::ofstream f(networks[0].dir / "bbsdata.net", std::ios::binary);
    for (const uint16_t node : {uint16_t{1}, uint16_t{2}, uint16_t{3}}) {
      net_system_list_rec rec{};
      rec.sysnum = node;
      std::memcpy(rec.name, "Test BBS", 8);
      f.write(reinterpret_cast<const char*>(&rec), sizeof(rec));
    }
  }

  Subs load() {
    Subs s(helper.datadir(), networks);
    EXPECT_TRUE(load_subs_for_subscribe(helper.config(), s));
    return s;
  }

  void save(const std::vector<subboard_t>& entries) {
    Subs s(helper.datadir(), networks);
    s.set_subs(entries);
    ASSERT_TRUE(s.Save());
  }

  std::vector<NetPacket> packets() {
    std::vector<NetPacket> result;
    for (int i = 0; i < 10; ++i) {
      const auto name = std::string("p1-r-00") + std::to_string(i) + ".net";
      const auto path = networks[0].dir / name;
      if (!std::filesystem::exists(path)) {
        break;
      }
      NetMailFile f(path, false);
      for (const auto& p : f) {
        result.push_back(p);
      }
    }
    return result;
  }

  SdkHelper helper;
  std::vector<Network> networks;
  subscribe_settings_t settings;
};

} // namespace

TEST_F(SubSubscribeTest, UsesBoardEditorDefaults) {
  const auto d = default_message_sub();
  EXPECT_EQ("** New WWIV Message Sub **", d.name);
  EXPECT_EQ("NONAME", d.filename);
  EXPECT_EQ(0, d.key);
  EXPECT_EQ("user.sl >= 10", d.read_acs);
  EXPECT_EQ("user.sl >= 20", d.post_acs);
  EXPECT_EQ(0, d.anony);
  EXPECT_EQ(5000, d.maxmsgs);
  EXPECT_EQ(2, d.storage_type);

  settings.conf = "AB";
  auto e = entry("hobby", 2, OPTION_AUTO | OPTION_NO_TAG | OPTION_ANSI);
  e.description = std::string(70, 'x');
  const auto s = make_network_sub(e, 0, settings);
  EXPECT_EQ(40u, s.name.size());
  EXPECT_EQ(60u, s.desc.size());
  EXPECT_EQ("hobby", s.filename);
  EXPECT_EQ(anony_no_tag, s.anony);
  EXPECT_EQ("AB", s.conf.to_string());
  ASSERT_EQ(1u, s.nets.size());
  EXPECT_EQ("HOBBY", s.nets[0].stype);
  EXPECT_EQ(2, s.nets[0].host);
  EXPECT_EQ(0, s.nets[0].net_num);
  EXPECT_EQ(3, s.nets[0].category);

  settings.apply_ansi = true;
  EXPECT_EQ(anony_no_tag | anony_ansi_only, make_network_sub(e, 0, settings).anony);
}

TEST_F(SubSubscribeTest, DetectsDuplicatesPerNetworkIgnoringCase) {
  save({make_network_sub(entry("GENCHAT"), 0, settings)});
  const auto subs = load();
  const auto hosts = load_subscribe_hosts(networks[0]);
  ASSERT_EQ(3u, hosts.size());
  EXPECT_EQ("Test BBS", hosts.at(2));

  EXPECT_EQ(0, find_subscribed_sub(subs, 0, "genchat"));
  EXPECT_EQ(-1, find_subscribed_sub(subs, 1, "genchat"));
  EXPECT_EQ(subscribe_status_t::carried,
            get_subscribe_status(subs, networks[0], 0, hosts, entry("GenChat")));
  EXPECT_EQ(subscribe_status_t::available,
            get_subscribe_status(subs, networks[1], 1, hosts, entry("GenChat")));
  EXPECT_EQ(subscribe_status_t::local,
            get_subscribe_status(subs, networks[0], 0, hosts, entry("LOCAL", 1)));
  EXPECT_EQ(subscribe_status_t::unknown_host,
            get_subscribe_status(subs, networks[0], 0, hosts, entry("UNKNOWN", 99)));
  EXPECT_EQ(subscribe_status_t::unknown_host,
            get_subscribe_status(subs, networks[0], 0, hosts, entry("ZERO", 0)));
  EXPECT_EQ(subscribe_status_t::invalid,
            get_subscribe_status(subs, networks[0], 0, hosts, entry("../BAD")));
}

TEST_F(SubSubscribeTest, MakesUniqueFilenames) {
  auto existing = default_message_sub();
  existing.filename = "GENCHAT";
  save({existing});
  write_text(helper.datadir() / "hobby.sub", "old");
  write_text(helper.msgsdir() / "games.dat", "old");
  const auto subs = load();

  EXPECT_EQ("genchat2", unique_sub_filename(helper.config(), subs, "GENCHAT"));
  EXPECT_EQ("hobby2", unique_sub_filename(helper.config(), subs, "HOBBY"));
  EXPECT_EQ("games2", unique_sub_filename(helper.config(), subs, "GAMES"));
  EXPECT_EQ("con2", unique_sub_filename(helper.config(), subs, "CON"));
  EXPECT_EQ("email2", unique_sub_filename(helper.config(), subs, "EMAIL"));
  EXPECT_EQ("new", unique_sub_filename(helper.config(), subs, "NEW"));
  EXPECT_EQ("new2", unique_sub_filename(helper.config(), subs, "NEW", {"NEW"}));

  auto custom = select("CUSTOM");
  custom.name = "My Custom Sub";
  custom.filename = "NEW";
  const auto plan =
      plan_subscriptions(helper.config(), subs, networks[0], 0, load_subscribe_hosts(networks[0]),
                         {select("NEW"), custom, select("new")}, settings);
  ASSERT_TRUE(plan.error.empty()) << plan.error;
  ASSERT_EQ(2u, plan.subs.size());
  EXPECT_EQ("new2", plan.subs[0].filename);
  EXPECT_EQ("new", plan.subs[1].filename);
  EXPECT_EQ("My Custom Sub", plan.subs[1].name);
  EXPECT_EQ(1u, plan.skipped.size());

  custom.filename = "hobby";
  EXPECT_FALSE(plan_subscriptions(helper.config(), subs, networks[0], 0,
                                  load_subscribe_hosts(networks[0]), {custom}, settings)
                   .error.empty());
  custom.filename = "../x";
  EXPECT_FALSE(plan_subscriptions(helper.config(), subs, networks[0], 0,
                                  load_subscribe_hosts(networks[0]), {custom}, settings)
                   .error.empty());
}

TEST_F(SubSubscribeTest, AppendsSubsUpdatesQscanAndQueuesRequests) {
  auto first = default_message_sub();
  first.name = "Local";
  first.filename = "local";
  save({first});

  auto& config = helper.config();
  const auto len = calculate_qscan_length(config.max_subs(), config.max_dirs());
  config.qscn_len(static_cast<uint16_t>(len));
  const size_t words = len / sizeof(uint32_t);
  std::vector<uint32_t> q(words * 3, 0);
  const size_t scan = 1 + (config.max_dirs() + 31u) / 32u;
  const size_t pointers = scan + (config.max_subs() + 31u) / 32u;
  q[words + pointers + 1] = 42;
  q[words + pointers] = 7;
  {
    std::ofstream f(helper.datadir() / "user.qsc", std::ios::binary);
    f.write(reinterpret_cast<const char*>(q.data()),
            static_cast<std::streamsize>(q.size() * sizeof(uint32_t)));
  }

  const auto result =
      add_subscriptions(config, networks, 0,
                        {select("AUTO1"), select("MANUAL", 3, 0), select("LOCAL", 1),
                         select("UNKNOWN", 50), select("AUTO2", 3)},
                        settings);
  ASSERT_TRUE(result.saved) << result.error;
  EXPECT_TRUE(result.warnings.empty());
  EXPECT_EQ(3u, result.added.size());
  EXPECT_EQ(2, result.requests);
  ASSERT_EQ(1u, result.manual.size());
  EXPECT_EQ("MANUAL (@3)", result.manual[0]);

  const auto subs = load();
  ASSERT_EQ(4, subs.size());
  EXPECT_EQ("local", subs.sub(size_t{0}).filename);
  EXPECT_EQ("auto1", subs.sub(size_t{1}).filename);
  EXPECT_EQ("manual", subs.sub(size_t{2}).filename);
  EXPECT_EQ("auto2", subs.sub(size_t{3}).filename);

  const auto p = packets();
  ASSERT_EQ(2u, p.size());
  EXPECT_EQ(main_type_sub_add_req, p[0].nh.main_type);
  EXPECT_EQ(2, p[0].nh.tosys);
  EXPECT_EQ(1, p[0].nh.touser);
  EXPECT_EQ(1, p[0].nh.fromsys);
  EXPECT_EQ(1, p[0].nh.fromuser);
  EXPECT_EQ(std::string("AUTO1\0", 6), p[0].text());
  EXPECT_EQ(3, p[1].nh.tosys);
  EXPECT_EQ(std::string("AUTO2\0", 6), p[1].text());

  std::vector<uint32_t> after(q.size(), 0);
  {
    std::ifstream f(helper.datadir() / "user.qsc", std::ios::binary);
    f.read(reinterpret_cast<char*>(after.data()),
           static_cast<std::streamsize>(after.size() * sizeof(uint32_t)));
  }
  EXPECT_EQ(0u, after[scan]);
  for (size_t user = 1; user < 3; ++user) {
    for (size_t n = 1; n <= 3; ++n) {
      EXPECT_TRUE(after[user * words + scan] & (uint32_t{1} << n));
      EXPECT_EQ(0u, after[user * words + pointers + n]);
    }
  }
  EXPECT_EQ(7u, after[words + pointers]);

  // A second attempt doesn't add duplicates or send more requests.
  const auto again = add_subscriptions(config, networks, 0, {select("auto1")}, settings);
  EXPECT_FALSE(again.saved);
  EXPECT_EQ(4, load().size());
  EXPECT_EQ(2u, packets().size());
}

TEST_F(SubSubscribeTest, OptionalEmailAndLocalOnly) {
  settings.email_manual = true;
  auto result = add_subscriptions(helper.config(), networks, 0, {select("MANUAL", 3, 0)}, settings);
  ASSERT_TRUE(result.saved) << result.error;
  EXPECT_EQ(1, result.emails);
  const auto p = packets();
  ASSERT_EQ(1u, p.size());
  EXPECT_EQ(main_type_email, p[0].nh.main_type);
  EXPECT_EQ(3, p[0].nh.tosys);

  settings.send_requests = false;
  result = add_subscriptions(helper.config(), networks, 0, {select("SILENT")}, settings);
  ASSERT_TRUE(result.saved) << result.error;
  EXPECT_EQ(0, result.requests);
  EXPECT_EQ(1u, packets().size());
}

TEST_F(SubSubscribeTest, EnforcesMaximumSubs) {
  helper.config().max_subs(2);
  const auto result = add_subscriptions(helper.config(), networks, 0,
                                        {select("ONE"), select("TWO"), select("THREE")}, settings);
  EXPECT_FALSE(result.saved);
  EXPECT_FALSE(result.error.empty());
  EXPECT_TRUE(packets().empty());
  EXPECT_FALSE(std::filesystem::exists(helper.datadir() / "subs.json"));

  const auto ok =
      add_subscriptions(helper.config(), networks, 0, {select("ONE"), select("TWO")}, settings);
  ASSERT_TRUE(ok.saved) << ok.error;
  EXPECT_EQ(2, load().size());
}

TEST_F(SubSubscribeTest, ReloadsAndRejectsChangesSinceReview) {
  auto initial = default_message_sub();
  initial.filename = "initial";
  save({initial});
  const std::vector<subscribe_selection_t> selections{select("NEW")};
  const auto before = load();
  const auto plan = plan_subscriptions(helper.config(), before, networks[0], 0,
                                       load_subscribe_hosts(networks[0]), selections, settings);

  auto concurrent = default_message_sub();
  concurrent.filename = "other";
  save({initial, concurrent});
  auto result = add_subscriptions(helper.config(), networks, 0, selections, settings, &plan);
  ASSERT_TRUE(result.saved) << result.error;
  auto subs = load();
  ASSERT_EQ(3, subs.size());
  EXPECT_EQ("other", subs.sub(size_t{1}).filename);
  EXPECT_EQ("new", subs.sub(size_t{2}).filename);

  const std::vector<subscribe_selection_t> next{select("NEXT")};
  const auto reviewed = plan_subscriptions(helper.config(), subs, networks[0], 0,
                                           load_subscribe_hosts(networks[0]), next, settings);
  write_text(helper.datadir() / "next.sub", "created elsewhere");
  result = add_subscriptions(helper.config(), networks, 0, next, settings, &reviewed);
  EXPECT_FALSE(result.saved);
  EXPECT_EQ(3, load().size());
  EXPECT_EQ(1u, packets().size());
}

TEST_F(SubSubscribeTest, RefusesCorruptSubsAndOtherNetworkTypes) {
  write_text(helper.datadir() / "subs.json", "not json");
  auto result = add_subscriptions(helper.config(), networks, 0, {select("NEW")}, settings);
  EXPECT_FALSE(result.saved);
  EXPECT_TRUE(packets().empty());

  std::filesystem::remove(helper.datadir() / "subs.json");
  networks[0].type = network_type_t::ftn;
  result = add_subscriptions(helper.config(), networks, 0, {select("NEW")}, settings);
  EXPECT_FALSE(result.saved);
  result = add_subscriptions(helper.config(), networks, 5, {select("NEW")}, settings);
  EXPECT_FALSE(result.saved);
}

TEST_F(SubSubscribeTest, BuildsDropRequest) {
  const auto p = make_sub_request_packet(main_type_sub_drop_req, 3, "GENCHAT", networks[0]);
  EXPECT_EQ(main_type_sub_drop_req, p.nh.main_type);
  EXPECT_EQ(3, p.nh.tosys);
  EXPECT_EQ(0, p.nh.minor_type);
  EXPECT_EQ(8u, p.nh.length);
}

TEST_F(SubSubscribeTest, UppercasesSubtypeInRequestPackets) {
  for (const auto type : {main_type_sub_add_req, main_type_sub_drop_req}) {
    const auto p = make_sub_request_packet(type, 2, "genChat", networks[0]);
    EXPECT_EQ(type, p.nh.main_type);
    EXPECT_EQ(std::string("GENCHAT\0", 8), p.text());
    EXPECT_EQ(8u, p.nh.length);
  }
}

TEST_F(SubSubscribeTest, QscanUpdatesOnlySubBitsAndLastReadPointers) {
  auto& config = helper.config();
  // Different numbers of directory and sub words distinguish the sections.
  config.max_dirs(32);
  config.max_subs(96);
  const auto len = calculate_qscan_length(config.max_subs(), config.max_dirs());
  config.qscn_len(static_cast<uint16_t>(len));
  // Word 0: current sub. Word 1: directories. Words 2-4: subs.
  // Words 5-100: last-read pointers.
  constexpr size_t words = 101;
  ASSERT_EQ(words * sizeof(uint32_t), len);

  std::vector<uint32_t> before(words * 3);
  for (size_t i = 0; i < before.size(); ++i) {
    before[i] = 0xA5A50000u | static_cast<uint32_t>(i);
  }
  const auto path = helper.datadir() / "user.qsc";
  {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(before.data()),
            static_cast<std::streamsize>(before.size() * sizeof(uint32_t)));
  }

  ASSERT_TRUE(update_qscan_for_added_subs(config, 31, 3));

  std::vector<uint32_t> after(before.size(), 0);
  {
    std::ifstream f(path, std::ios::binary);
    f.read(reinterpret_cast<char*>(after.data()),
           static_cast<std::streamsize>(after.size() * sizeof(uint32_t)));
  }
  auto expected = before;
  for (size_t user = 1; user < 3; ++user) {
    const size_t base = user * words;
    expected[base + 2] |= 0x80000000u; // sub 31
    expected[base + 3] |= 0x00000003u; // subs 32 and 33
    expected[base + 5 + 31] = 0;
    expected[base + 5 + 32] = 0;
    expected[base + 5 + 33] = 0;
  }
  EXPECT_EQ(expected, after);
  for (size_t user = 0; user < 3; ++user) {
    EXPECT_EQ(before[user * words + 1], after[user * words + 1]);
  }
}

TEST_F(SubSubscribeTest, AppliesNetworkValidationFlag) {
  const auto validated = parse_subs_lst_line("VALID   2 RN Validated sub");
  ASSERT_TRUE(validated);
  const auto normal = parse_subs_lst_line("NORMAL  2 R Normal sub");
  ASSERT_TRUE(normal);

  const auto result = add_subscriptions(
      helper.config(), networks, 0,
      {subscribe_selection_t{*validated, {}, {}}, subscribe_selection_t{*normal, {}, {}}},
      settings);
  ASSERT_TRUE(result.saved) << result.error;
  const auto subs = load();
  ASSERT_EQ(2, subs.size());
  EXPECT_EQ(anony_val_net, subs.sub(size_t{0}).anony);
  EXPECT_EQ(0, subs.sub(size_t{1}).anony);
}

TEST_F(SubSubscribeTest, HandlesHostNumberLimits) {
  const auto highest = parse_subs_lst_line("HIGH    32764 R Highest host");
  ASSERT_TRUE(highest);
  EXPECT_EQ(32764, highest->host);

  {
    std::ofstream f(networks[0].dir / "bbsdata.net", std::ios::binary | std::ios::app);
    for (const uint16_t node :
         {uint16_t{32764}, uint16_t{32767}, uint16_t{40000}, uint16_t{65535}}) {
      net_system_list_rec rec{};
      rec.sysnum = node;
      f.write(reinterpret_cast<const char*>(&rec), sizeof(rec));
    }
  }
  const auto hosts = load_subscribe_hosts(networks[0]);
  const auto subs = load();
  EXPECT_EQ(subscribe_status_t::available,
            get_subscribe_status(subs, networks[0], 0, hosts, *highest));

  // WWIV stores the host of a sub as a signed 16-bit number.
  for (const auto* host : {"32768", "40000", "65535", "-1"}) {
    const auto e = parse_subs_lst_line(std::string("TOOBIG  ") + host + " R Unsupported host");
    ASSERT_TRUE(e) << host;
    EXPECT_EQ(0, e->host) << host;
    EXPECT_EQ(subscribe_status_t::unknown_host,
              get_subscribe_status(subs, networks[0], 0, hosts, *e))
        << host;
  }

  const auto result = add_subscriptions(helper.config(), networks, 0,
                                        {subscribe_selection_t{*highest, {}, {}}}, settings);
  ASSERT_TRUE(result.saved) << result.error;
  const auto p = packets();
  ASSERT_EQ(1u, p.size());
  EXPECT_EQ(32764, p[0].nh.tosys);
}

TEST_F(SubSubscribeTest, TogglesConferenceKeys) {
  auto conf = toggle_subscribe_conference("", 's');
  EXPECT_EQ("S", conf);
  conf = toggle_subscribe_conference(conf, 'A');
  EXPECT_EQ("AS", conf);
  conf = toggle_subscribe_conference(conf, 's');
  EXPECT_EQ("A", conf);
  conf = toggle_subscribe_conference(conf, 'A');
  EXPECT_EQ("", conf);
  EXPECT_EQ("BC", toggle_subscribe_conference("abbc", 'A'));
}

TEST_F(SubSubscribeTest, FindsUnknownConferenceKeys) {
  std::set<conference_t> confs;
  for (const auto key : {'A', 'S'}) {
    conference_t c{};
    c.key.key(key);
    confs.insert(c);
  }
  EXPECT_EQ("", unknown_subscribe_conferences("", confs));
  EXPECT_EQ("", unknown_subscribe_conferences("AS", confs));
  EXPECT_EQ("", unknown_subscribe_conferences("as", confs));
  EXPECT_EQ("BZ", unknown_subscribe_conferences("aBsZ", confs));
  EXPECT_EQ("A", unknown_subscribe_conferences("a", {}));
}

namespace {

subboard_t networked_sub(const std::string& name, int net_num, const std::string& stype,
                         int16_t host) {
  auto s = default_message_sub();
  s.name = name;
  s.filename = name;
  subboard_network_data_t n{};
  n.stype = stype;
  n.net_num = static_cast<int16_t>(net_num);
  n.host = host;
  s.nets.push_back(n);
  return s;
}

subs_lst_t subs_list(std::initializer_list<subs_lst_entry_t> entries) {
  subs_lst_t list;
  list.found = true;
  list.entries = entries;
  return list;
}

} // namespace

TEST_F(SubSubscribeTest, FlagsSubtypeMissingFromSubsLst) {
  save({networked_sub("gone", 0, "GONE", 2)});
  const auto subs = load();
  const auto hosts = load_subscribe_hosts(networks[0]);
  const auto stale = find_stale_subs(subs, networks[0], 0, subs_list({entry("OTHER", 2)}), hosts);
  ASSERT_EQ(1u, stale.size());
  EXPECT_EQ("GONE", stale[0].stype);
  EXPECT_EQ("gone", stale[0].name);
  EXPECT_FALSE(stale[0].listed);
  ASSERT_EQ(1u, stale[0].reasons.size());
  EXPECT_EQ(stale_sub_reason_t::not_listed, stale[0].reasons[0]);
}

TEST_F(SubSubscribeTest, FlagsHostMismatch) {
  save({networked_sub("moved", 0, "MOVED", 2)});
  const auto subs = load();
  const auto hosts = load_subscribe_hosts(networks[0]);
  const auto stale = find_stale_subs(subs, networks[0], 0, subs_list({entry("MOVED", 3)}), hosts);
  ASSERT_EQ(1u, stale.size());
  EXPECT_TRUE(stale[0].listed);
  EXPECT_EQ(3, stale[0].listed_host);
  ASSERT_EQ(1u, stale[0].reasons.size());
  EXPECT_EQ(stale_sub_reason_t::host_mismatch, stale[0].reasons[0]);
  EXPECT_EQ("subs.lst lists host @3 instead of @2",
            stale_sub_reason_text(stale[0], stale[0].reasons[0]));
}

TEST_F(SubSubscribeTest, FlagsHostMissingFromNodeList) {
  save({networked_sub("lost", 0, "LOST", 9)});
  const auto subs = load();
  const auto hosts = load_subscribe_hosts(networks[0]);
  ASSERT_FALSE(hosts.contains(9));
  const auto stale = find_stale_subs(subs, networks[0], 0, subs_list({entry("LOST", 9)}), hosts);
  ASSERT_EQ(1u, stale.size());
  ASSERT_EQ(1u, stale[0].reasons.size());
  EXPECT_EQ(stale_sub_reason_t::host_missing, stale[0].reasons[0]);
}

TEST_F(SubSubscribeTest, DoesNotFlagSelfHostedSubs) {
  save({networked_sub("here", 0, "HERE", 0), networked_sub("mine", 0, "MINE", 1),
        networked_sub("local", 0, "LOCAL", 0)});
  const auto subs = load();
  const auto hosts = load_subscribe_hosts(networks[0]);
  // Not listed, and the listed host differs, but this board hosts these subs.
  const auto stale =
      find_stale_subs(subs, networks[0], 0, subs_list({entry("MINE", 2), entry("LOCAL", 3)}), hosts);
  EXPECT_TRUE(stale.empty());
}

TEST_F(SubSubscribeTest, DoesNotFlagHealthySubs) {
  save({networked_sub("good", 0, "GOOD", 2), networked_sub("other", 1, "OTHER", 9)});
  const auto subs = load();
  const auto hosts = load_subscribe_hosts(networks[0]);
  const auto stale = find_stale_subs(subs, networks[0], 0, subs_list({entry("GOOD", 2)}), hosts);
  EXPECT_TRUE(stale.empty());
}

TEST_F(SubSubscribeTest, MatchesStaleSubtypesIgnoringCase) {
  save({networked_sub("mixed", 0, "GenChat", 2), networked_sub("gone", 0, "OldSub", 3)});
  const auto subs = load();
  const auto hosts = load_subscribe_hosts(networks[0]);
  const auto stale =
      find_stale_subs(subs, networks[0], 0, subs_list({entry("GENCHAT", 2)}), hosts);
  ASSERT_EQ(1u, stale.size());
  EXPECT_EQ("OldSub", stale[0].stype);
  ASSERT_EQ(1u, stale[0].reasons.size());
  EXPECT_EQ(stale_sub_reason_t::not_listed, stale[0].reasons[0]);
}

TEST_F(SubSubscribeTest, SkipsNodeListCheckWhenNodeListIsEmpty) {
  save({networked_sub("good", 0, "GOOD", 2)});
  const auto subs = load();
  const subscribe_hosts_t hosts;
  const auto stale = find_stale_subs(subs, networks[0], 0, subs_list({entry("GOOD", 2)}), hosts);
  EXPECT_TRUE(stale.empty());
}

TEST_F(SubSubscribeTest, SkipsSubsLstChecksWhenListIsMissingOrEmpty) {
  save({networked_sub("good", 0, "GOOD", 2), networked_sub("lost", 0, "LOST", 9)});
  const auto subs = load();
  const auto hosts = load_subscribe_hosts(networks[0]);

  const subs_lst_t missing;
  auto empty = subs_list({});
  auto not_found = subs_list({entry("GOOD", 3)});
  not_found.found = false;

  for (const auto& list : {missing, empty, not_found}) {
    const auto stale = find_stale_subs(subs, networks[0], 0, list, hosts);
    // The host node is still checked against bbsdata.net.
    ASSERT_EQ(1u, stale.size());
    EXPECT_EQ("LOST", stale[0].stype);
    EXPECT_FALSE(stale[0].listed);
    ASSERT_EQ(1u, stale[0].reasons.size());
    EXPECT_EQ(stale_sub_reason_t::host_missing, stale[0].reasons[0]);
  }
}

TEST_F(SubSubscribeTest, FindsUnknownConferenceKeysIgnoringConfiguredKeyCase) {
  std::set<conference_t> confs;
  conference_t c{};
  c.key.key('a');
  confs.insert(c);
  EXPECT_EQ("", unknown_subscribe_conferences("A", confs));
  EXPECT_EQ("", unknown_subscribe_conferences("a", confs));
  EXPECT_EQ("B", unknown_subscribe_conferences("AB", confs));
}
