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
#include "sdk/wwivd_config.h"

#include "core/test/file_helper.h"
#include "sdk/config.h"
#include "gtest/gtest.h"

using namespace wwiv::sdk;

// matrix_filename (and the fake mailer settings) are saved and read back.
TEST(WwivdConfigTest, SaveAndLoad) {
  wwiv::core::test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  wwivd_config_t c{};
  c.matrix_filename = "matrix";
  c.blocking.mailer_filename = "mymailer";
  c.blocking.mailer_seconds = 7;
  c.blocking.country_lookup = "database";
  c.blocking.country_database = "data/country.mmdb";
  ASSERT_TRUE(c.Save(config));

  wwivd_config_t loaded{};
  ASSERT_TRUE(loaded.Load(config));
  EXPECT_EQ("matrix", loaded.matrix_filename);
  EXPECT_EQ("mymailer", loaded.blocking.mailer_filename);
  EXPECT_EQ(7, loaded.blocking.mailer_seconds);
  EXPECT_EQ("database", loaded.blocking.country_lookup);
  EXPECT_EQ("data/country.mmdb", loaded.blocking.country_database);
}

// What Load() makes of a wwivd.json from before country_lookup.
static wwivd_blocking_t LoadOldCountrySettings(bool use_dns_cc, const std::string& server) {
  wwiv::core::test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  wwivd_config_t c{};
  c.blocking.use_dns_cc = use_dns_cc;
  c.blocking.dns_cc_server = server;
  EXPECT_TRUE(c.Save(config));
  wwivd_config_t loaded{};
  EXPECT_TRUE(loaded.Load(config));
  return loaded.blocking;
}

TEST(WwivdConfigTest, UpgradeCountryLookup) {
  const auto dns = LoadOldCountrySettings(true, "cc.example.com");
  EXPECT_EQ("dns", dns.country_lookup);
  EXPECT_EQ("cc.example.com", dns.dns_cc_server);

  const auto unused = LoadOldCountrySettings(false, "cc.example.com");
  EXPECT_EQ("off", unused.country_lookup);
  EXPECT_EQ("cc.example.com", unused.dns_cc_server);

  // The old default, which is gone.
  const auto nerd = LoadOldCountrySettings(true, "zz.countries.nerd.dk");
  EXPECT_EQ("off", nerd.country_lookup);
  EXPECT_EQ("", nerd.dns_cc_server);
}
