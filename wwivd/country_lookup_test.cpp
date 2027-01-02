/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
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
/**************************************************************************/
#include "wwivd/country_lookup.h"

#include "core/fake_clock.h"
#include "core/test/file_helper.h"
#include "httplib.h"
#include "sdk/wwivd_config.h"
#include "gtest/gtest.h"
#include <atomic>
#include <chrono>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::wwivd;

namespace {

// Just enough of https://maxmind.github.io/MaxMind-DB/ to write a tiny file.
std::string mmdb_string(const std::string& s) { return static_cast<char>(0x40 | s.size()) + s; }

std::string mmdb_map(const std::vector<std::pair<std::string, std::string>>& items) {
  std::string out(1, static_cast<char>(0xe0 | items.size()));
  for (const auto& [key, value] : items) {
    out += mmdb_string(key) + value;
  }
  return out;
}

std::string mmdb_uint(int type, int value) {
  // Types over 7 are an extended type.
  auto out = type > 7 ? std::string{'\x01', static_cast<char>(type - 7)}
                      : std::string(1, static_cast<char>((type << 5) | 1));
  return out + static_cast<char>(value);
}

// An IPv4 database with a country for each half: 0.0.0.0/1 has low, and 128.0.0.0/1 has high.
void write_mmdb(const std::filesystem::path& file, const std::string& low,
                const std::string& high) {
  constexpr auto UINT16 = 5;
  constexpr auto UINT32 = 6;
  constexpr auto UINT64 = 9;
  // One node of two 24 bit records. A record over the node count is where its
  // data is, plus the node count and the 16 byte separator.
  const auto high_record = static_cast<char>(1 + 16 + low.size());
  const std::string tree{'\0', '\0', 1 + 16, '\0', '\0', high_record};
  std::ofstream out(file, std::ios::binary);
  out << tree << std::string(16, '\0') << low << high << "\xab\xcd\xefMaxMind.com"
      << mmdb_map({{"node_count", mmdb_uint(UINT32, 1)},
                   {"record_size", mmdb_uint(UINT16, 24)},
                   {"ip_version", mmdb_uint(UINT16, 4)},
                   {"database_type", mmdb_string("Test")},
                   {"binary_format_major_version", mmdb_uint(UINT16, 2)},
                   {"binary_format_minor_version", mmdb_uint(UINT16, 0)},
                   {"build_epoch", mmdb_uint(UINT64, 1)},
                   // No languages (an empty array) or descriptions.
                   {"languages", std::string{'\0', '\x04'}},
                   {"description", mmdb_map({})}});
}

std::string maxmind_country(const std::string& code) {
  return mmdb_map({{"country", mmdb_map({{"iso_code", mmdb_string(code)}})}});
}

std::string ipinfo_country(const std::string& code) {
  return mmdb_map({{"country", mmdb_string("A Country")}, {"country_code", mmdb_string(code)}});
}

// A web service on this machine.
class CountryWebTest : public testing::Test {
protected:
  void SetUp() override {
    server_.Get("/ip/(.*)", [this](const httplib::Request& req, httplib::Response& res) {
      ++requests_;
      asked_ = req.matches[1];
      res.status = status_;
      res.set_content(body_, "application/json");
    });
    const auto port = server_.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    service_ = {"test", "Test", "http://127.0.0.1:" + std::to_string(port), "/ip/",
                "/location/country"};
    thread_ = std::thread([this] { server_.listen_after_bind(); });
    server_.wait_until_ready();
  }

  void TearDown() override {
    server_.stop();
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  httplib::Server server_;
  std::thread thread_;
  // The server's thread is idle while a test changes or reads these.
  std::atomic<int> requests_{0};
  std::string asked_;
  std::string body_{R"({"location": {"country": "DE"}})"};
  int status_{200};
  country_web_service_t service_;
  FakeClock clock_{DateTime::now()};
};

} // namespace

TEST(CountryLookupTest, Iso3166Numeric) {
  EXPECT_EQ(840, iso3166_numeric("US"));
  EXPECT_EQ(276, iso3166_numeric("de"));
  EXPECT_EQ(4, iso3166_numeric("AF"));
  EXPECT_EQ(0, iso3166_numeric("XK"));
  EXPECT_EQ(0, iso3166_numeric(""));
}

TEST(CountryLookupTest, Create) {
  test::FileHelper helper;
  SystemClock clock;
  wwivd_blocking_t b{};
  b.block_cc_countries = {276};
  const auto create = [&](const std::string& lookup) {
    b.country_lookup = lookup;
    return create_country_lookup(b, helper.TempDir(), clock);
  };
  EXPECT_FALSE(create(""));
  EXPECT_FALSE(create("off"));
  EXPECT_FALSE(create("nonsense"));
  // Neither is set up yet.
  EXPECT_FALSE(create("dns"));
  EXPECT_FALSE(create("database"));

  b.dns_cc_server = "cc.example.com";
  EXPECT_TRUE(create("dns"));
  for (const auto& service : country_web_services()) {
    EXPECT_TRUE(create(service.id)) << service.id;
  }

  // Relative to the BBS directory.
  write_mmdb(helper.TempDir() / "test.mmdb", maxmind_country("US"), maxmind_country("DE"));
  b.country_database = "test.mmdb";
  const auto database = create("database");
  ASSERT_TRUE(database);
  EXPECT_EQ(840, database->country("8.8.8.8"));

  // There's no reason to look.
  b.block_cc_countries.clear();
  EXPECT_FALSE(create("database"));
}

TEST(CountryLookupTest, Database) {
  test::FileHelper helper;
  const auto file = helper.TempDir() / "test.mmdb";
  const auto lookup = create_database_lookup(file);
  ASSERT_TRUE(lookup);
  // It isn't there yet.
  EXPECT_EQ(0, lookup->country("8.8.8.8"));

  write_mmdb(file, maxmind_country("US"), maxmind_country("DE"));
  EXPECT_EQ(840, lookup->country("8.8.8.8"));
  EXPECT_EQ(276, lookup->country("200.1.1.1"));
  // Not in an IPv4 database.
  EXPECT_EQ(0, lookup->country("2001:db8::1"));
  EXPECT_EQ(0, lookup->country("nonsense"));

  // A new version, with IPinfo's layout.
  write_mmdb(file, ipinfo_country("JP"), ipinfo_country("CA"));
  EXPECT_EQ(392, lookup->country("8.8.8.8"));
  EXPECT_EQ(124, lookup->country("200.1.1.1"));

  std::ofstream(file, std::ios::trunc) << "This isn't a database.";
  EXPECT_EQ(0, lookup->country("8.8.8.8"));
}

TEST_F(CountryWebTest, RemembersForADay) {
  const auto lookup = create_web_lookup(service_, clock_);
  ASSERT_TRUE(lookup);
  EXPECT_EQ(276, lookup->country("1.2.3.4"));
  EXPECT_EQ("1.2.3.4", asked_);
  EXPECT_EQ(276, lookup->country("1.2.3.4"));
  EXPECT_EQ(1, requests_);

  EXPECT_EQ(276, lookup->country("2001:db8::1"));
  EXPECT_EQ("2001:db8::1", asked_);
  // In the same /64.
  EXPECT_EQ(276, lookup->country("2001:db8::2"));
  EXPECT_EQ(2, requests_);

  clock_.tick(std::chrono::hours(25));
  body_ = R"({"location": {"country": "US"}})";
  EXPECT_EQ(840, lookup->country("1.2.3.4"));
  EXPECT_EQ(3, requests_);
}

TEST_F(CountryWebTest, NoCountry) {
  const auto lookup = create_web_lookup(service_, clock_);
  body_ = R"({"is_bogon": true})";
  EXPECT_EQ(0, lookup->country("1.2.3.4"));
  // That was an answer, so it can still ask about others.
  body_ = R"({"location": {"country": "DE"}})";
  EXPECT_EQ(276, lookup->country("1.2.3.5"));

  // country.is does this.
  status_ = 404;
  EXPECT_EQ(0, lookup->country("1.2.3.6"));
  status_ = 200;
  EXPECT_EQ(276, lookup->country("1.2.3.7"));
}

// Callers don't each wait for a service that's down.
TEST_F(CountryWebTest, WaitsAfterFailure) {
  const auto lookup = create_web_lookup(service_, clock_);
  status_ = 429;
  EXPECT_EQ(0, lookup->country("1.2.3.4"));
  status_ = 200;
  EXPECT_EQ(0, lookup->country("1.2.3.4"));
  EXPECT_EQ(1, requests_);

  clock_.tick(std::chrono::minutes(2));
  EXPECT_EQ(276, lookup->country("1.2.3.4"));

  body_ = "<html>Not JSON</html>";
  EXPECT_EQ(0, lookup->country("1.2.3.5"));
  // It still knows this one.
  EXPECT_EQ(276, lookup->country("1.2.3.4"));
}
