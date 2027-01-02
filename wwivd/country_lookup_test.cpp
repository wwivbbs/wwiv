/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services         */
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
#include "wwivd/country_lookup.h"

#include "gtest/gtest.h"
#include <string>

using namespace wwiv::wwivd;

TEST(CountryLookupTest, IsHttpCcServer) {
  EXPECT_TRUE(is_http_cc_server("http://api.internetdata.io"));
  EXPECT_TRUE(is_http_cc_server("https://api.internetdata.io"));
  EXPECT_FALSE(is_http_cc_server("zz.countries.nerd.dk"));
  EXPECT_FALSE(is_http_cc_server(""));
}

TEST(CountryLookupTest, Iso3166Numeric) {
  EXPECT_EQ(840, iso3166_numeric("US"));
  EXPECT_EQ(826, iso3166_numeric("GB"));
  EXPECT_EQ(276, iso3166_numeric("de"));
  EXPECT_EQ(4, iso3166_numeric("AF"));
  EXPECT_EQ(0, iso3166_numeric("XK"));
  EXPECT_EQ(0, iso3166_numeric(""));
}

TEST(CountryLookupTest, CountryCodeFromJson) {
  EXPECT_EQ(840, country_code_from_json(
                     R"({"ip": "8.8.8.8", "location": {"country": "US", "country_name": "United States"}})"));
  EXPECT_EQ(124, country_code_from_json(R"({"location": {"country": "CA"}})"));
}

TEST(CountryLookupTest, CountryCodeFromJson_Missing) {
  EXPECT_EQ(0, country_code_from_json(R"({"ip": "10.0.0.1", "is_bogon": true})"));
  EXPECT_EQ(0, country_code_from_json(R"({"location": {}})"));
  EXPECT_EQ(0, country_code_from_json(R"({"location": "US"})"));
  EXPECT_EQ(0, country_code_from_json("<html>Bad Gateway</html>"));
  EXPECT_EQ(0, country_code_from_json(""));
}
