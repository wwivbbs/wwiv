/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2026, WWIV Software Services             */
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
#include "wwivd/wwivd_http.h"

#include "core/clock.h"
#include "core/datafile.h"
#include "core/file.h"
#include "core/test/file_helper.h"
#include "core/textfile.h"
#include "fmt/printf.h"
#include "gtest/gtest.h"
#include "httplib.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/vardec.h"
#include "sdk/wwivd_config.h"
#include "wwivd/connection_data.h"
#include "wwivd/ips.h"
#include "wwivd/node_manager.h"
#include <filesystem>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::wwivd;

namespace {

// The two line formats bbs/lilo.cpp writes.
std::string with_city(long caller, const std::string& name) {
  return fmt::sprintf("|#1%-6ld %-25.25s %-5.5s %-5.5s %-15.15s %-2.2s %-3.3s %-8.8s %2d", caller,
                      name, "17:04", "11/28", "Seattle", "WA", "USA", "Telnet", 2);
}

std::string with_city(long caller, const std::string& name, const std::string& city,
                      const std::string& state, const std::string& country, int ontoday) {
  return fmt::sprintf("|#1%-6ld %-25.25s %-5.5s %-5.5s %-15.15s %-2.2s %-3.3s %-8.8s %2d", caller,
                      name, "17:04", "11/28", city, state, country, "Telnet", ontoday);
}

std::string without_city(long caller, const std::string& name) {
  return fmt::sprintf("|#1%-6ld %-25.25s %-10.10s %-5.5s %-5.5s %-20.20s %2d", caller, name,
                      "English", "17:04", "11/28", "Telnet", 3);
}

} // namespace

TEST(ParseLastOnLineTest, WithCity) {
  const auto e = ParseLastOnLine(with_city(1234, "Rushfan #1"));
  ASSERT_TRUE(e);
  EXPECT_EQ(1234, e->caller_num);
  EXPECT_EQ("Rushfan #1", e->username);
  EXPECT_EQ("17:04", e->time);
  EXPECT_EQ("11/28", e->date);
  EXPECT_EQ("Seattle", e->city);
  EXPECT_EQ("WA", e->state);
  EXPECT_EQ("USA", e->country);
  EXPECT_EQ("Telnet", e->speed);
  EXPECT_EQ(2, e->ontoday);
}

TEST(ParseLastOnLineTest, WithoutCity) {
  const auto e = ParseLastOnLine(without_city(1234, "Rushfan #1"));
  ASSERT_TRUE(e);
  EXPECT_EQ("Rushfan #1", e->username);
  EXPECT_EQ("English", e->language);
  EXPECT_EQ("17:04", e->time);
  EXPECT_EQ("11/28", e->date);
  EXPECT_EQ("Telnet", e->speed);
  EXPECT_EQ(3, e->ontoday);
  EXPECT_TRUE(e->city.empty());
}

// %-6ld is a minimum width: a 7-digit caller number shifts every field.
TEST(ParseLastOnLineTest, SevenDigitCallerNumber) {
  for (const auto& line : {with_city(1234567, "Rushfan #1"), without_city(1234567, "Rushfan #1")}) {
    const auto e = ParseLastOnLine(line);
    ASSERT_TRUE(e) << line;
    EXPECT_EQ(1234567, e->caller_num);
    EXPECT_EQ("Rushfan #1", e->username);
    EXPECT_EQ("17:04", e->time);
  }
}

// A blank column is still its full width: it isn't a separator.
TEST(ParseLastOnLineTest, BlankCityStateCountry) {
  const auto e = ParseLastOnLine(with_city(1234, "Rushfan #1", "", "", "", 2));
  ASSERT_TRUE(e);
  EXPECT_EQ("Rushfan #1", e->username);
  EXPECT_EQ("17:04", e->time);
  EXPECT_TRUE(e->city.empty());
  EXPECT_TRUE(e->state.empty());
  EXPECT_TRUE(e->country.empty());
  EXPECT_EQ("Telnet", e->speed);
  EXPECT_EQ(2, e->ontoday);
}

TEST(ParseLastOnLineTest, BlankStateOnly) {
  const auto e = ParseLastOnLine(with_city(1234, "Rushfan #1", "London", "", "GBR", 1));
  ASSERT_TRUE(e);
  EXPECT_EQ("London", e->city);
  EXPECT_TRUE(e->state.empty());
  EXPECT_EQ("GBR", e->country);
  EXPECT_EQ(1, e->ontoday);
}

// %2d is a minimum width too.
TEST(ParseLastOnLineTest, ThreeDigitOnToday) {
  const auto e = ParseLastOnLine(with_city(1234, "Rushfan #1", "Seattle", "WA", "USA", 123));
  ASSERT_TRUE(e);
  EXPECT_EQ(123, e->ontoday);
}

TEST(ParseLastOnLineTest, Garbage) {
  EXPECT_FALSE(ParseLastOnLine(""));
  EXPECT_FALSE(ParseLastOnLine("|#1"));
  EXPECT_FALSE(ParseLastOnLine("not a laston line"));
  EXPECT_FALSE(ParseLastOnLine("123"));
}

TEST(LastCallerTest, NewestLine) {
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile(
      "laston.txt", with_city(1, "First #2") + "\r\n" + without_city(2, "Second #3") + "\r\n\r\n");
  const auto e = LastCaller(fn);
  ASSERT_TRUE(e);
  EXPECT_EQ("Second #3", e->username);
}

// A bad newest line doesn't fall back to an older caller.
TEST(LastCallerTest, BadNewestLine) {
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile("laston.txt", with_city(1, "First #2") + "\r\ngarbage\r\n");
  EXPECT_FALSE(LastCaller(fn));
  EXPECT_EQ(1u, ParseLastOnFile(fn).size());
}

TEST(LastCallerTest, MissingFile) {
  wwiv::core::test::FileHelper helper;
  EXPECT_FALSE(LastCaller(helper.TempDir() / "laston.txt"));
}

TEST(ParseLastOnFileTest, SkipsWhatItCantParse) {
  wwiv::core::test::FileHelper helper;
  const auto fn = helper.CreateTempFile(
      "laston.txt", with_city(1, "First #2") + "\r\n\r\ngarbage\r\n" + without_city(2, "Second #3"));
  const auto entries = ParseLastOnFile(fn);
  ASSERT_EQ(2u, entries.size());
  EXPECT_EQ("First #2", entries[0].username);
  EXPECT_EQ("Second #3", entries[1].username);
}

namespace {

class HttpHandlerTest : public testing::Test {
protected:
  HttpHandlerTest() {
    EXPECT_TRUE(helper_.Mkdir("data"));
    EXPECT_TRUE(helper_.Mkdir("gfiles"));
    config_.set_paths_for_test(helper_.Dir("data"), {}, helper_.Dir("gfiles"), {}, {}, {});
    wwivd_matrix_entry_t b{};
    b.name = "TEST";
    b.start_node = 1;
    b.end_node = 2;
    b.wwiv_bbs = false;
    nodes_["TEST"] = std::make_shared<NodeManager>(config_, b);
  }

  void write(const std::filesystem::path& path, const std::string& text) {
    TextFile f(path, "wb");
    f.Write(text);
  }

  static nlohmann::json parse(const httplib::Response& res) {
    return nlohmann::json::parse(res.body);
  }

  wwiv::core::test::FileHelper helper_;
  Config config_{helper_.TempDir(), config_t{}};
  wwivd_config_t c_{};
  std::map<const std::string, std::shared_ptr<NodeManager>> nodes_;
  ConnectionData data_{&config_, &c_, &nodes_, nullptr};
  httplib::Request req_;
  httplib::Response res_;
};

} // namespace

TEST_F(HttpHandlerTest, Status) {
  ASSERT_EQ(1, nodes_["TEST"]->AcquireNode("1.2.3.4"));
  req_.path = "/status";
  StatusHandler(&nodes_, &config_, req_, res_);
  const auto s = parse(res_)["status"];
  EXPECT_EQ(2, s["num_instances"]);
  EXPECT_EQ(1, s["used_instances"]);
  EXPECT_EQ("TEST Node #2 Waiting for Call", s["lines"][1]);
}

TEST_F(HttpHandlerTest, Instances) {
  ASSERT_EQ(1, nodes_["TEST"]->AcquireNode("1.2.3.4"));
  req_.path = "/instances";
  StatusHandler(&nodes_, &config_, req_, res_);
  const auto lines = parse(res_)["status"]["lines"];
  ASSERT_EQ(2u, lines.size());
  EXPECT_EQ(1, lines[0]["node"]);
  EXPECT_EQ("1.2.3.4", lines[0]["remote"]);
  EXPECT_EQ(true, lines[0]["connected"]);
  EXPECT_EQ(false, lines[1]["connected"]);
}

TEST_F(HttpHandlerTest, Blocking) {
  write(FilePath(config_.datadir(), "goodip.txt"), "10.0.0.1#home\r\n");
  write(FilePath(config_.datadir(), "badip.txt"),
        "# comment\r\n1.2.3.4 # AutoBlocked by wwivd on: 2026-01-02T03:04:05\r\n5.6.7.8\r\n");
  SystemClock clock;
  data_.good_ips_ = std::make_shared<GoodIp>(FilePath(config_.datadir(), "goodip.txt"));
  data_.bad_ips_ = std::make_shared<BadIp>(FilePath(config_.datadir(), "badip.txt"), clock);
  BlockingHandler(&data_, req_, res_);
  const auto j = parse(res_);
  ASSERT_EQ(1, j["whitelist_count"]);
  EXPECT_EQ("10.0.0.1", j["whitelist"][0]["ip"]);
  EXPECT_EQ("home", j["whitelist"][0]["added_date"]);
  ASSERT_EQ(2, j["blacklist_count"]);
  EXPECT_EQ("1.2.3.4", j["blacklist"][0]["ip"]);
  EXPECT_EQ("2026-01-02T03:04:05", j["blacklist"][0]["added_date"]);
  EXPECT_GT(j["blacklist"][0]["added_timestamp"], 0);
  EXPECT_EQ("5.6.7.8", j["blacklist"][1]["ip"]);
  EXPECT_EQ(0, j["auto_blocked_count"]);
}

// Names on disk are CP437, but JSON must be UTF-8: writing them as they are
// throws, so the whole request failed.
TEST_F(HttpHandlerTest, LastOnWithHighAscii) {
  write(FilePath(config_.gfilesdir(), "laston.txt"), with_city(1, "Ren\x82 #2") + "\r\n");
  LastOnHandler(&data_, req_, res_);
  const auto j = parse(res_);
  ASSERT_EQ(1, j["count"]);
  EXPECT_EQ("Ren\xC3\xA9 #2", j["entries"][0]["username"]);
}

TEST_F(HttpHandlerTest, Sysop) {
  statusrec_t st{};
  st.callstoday = 5;
  st.callernum1 = 200;
  st.days = 100;
  st.activetoday = 144;
  {
    DataFile<statusrec_t> f(FilePath(config_.datadir(), STATUS_DAT),
                            File::modeBinary | File::modeReadWrite | File::modeCreateFile);
    ASSERT_TRUE(f.Write(&st));
  }
  write(FilePath(config_.gfilesdir(), "laston.txt"),
        with_city(1, "First #2") + "\r\n" + with_city(2, "Ren\x82 #3") + "\r\n");
  SysopHandler(&data_, req_, res_);
  const auto j = parse(res_);
  EXPECT_EQ(5, j["calls_today"]);
  EXPECT_EQ(200, j["total_calls"]);
  EXPECT_EQ("2.00", j["call_day_ratio"]);
  EXPECT_EQ("10.00", j["mins_used_today_percent"]);
  EXPECT_EQ("Ren\xC3\xA9 #3", j["last_user"]);
  EXPECT_EQ("Not Available", j["chat_status"]);
  EXPECT_EQ(0, j["feedback_waiting"]);
}
