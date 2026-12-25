/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services              */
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
#include "bbs/bbs_helper.h"
#include "bbs/newuser.h"
#include "core/file.h"
#include "core/textfile.h"
#include "sdk/filenames.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <string>

using namespace wwiv::core;

class CheckZipTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    const auto dir = FilePath(a()->config()->datadir(), ZIPCITY_DIR);
    std::filesystem::create_directories(dir);
    TextFile f(FilePath(dir, "zip9.dat"), "wt");
    f.Write("90001\tCA\tLOS ANGELES\n"
            "90002\tCA\tABCDEFGHIJKLMNOPQRSTUVWXYZABC DEF\n"
            "bad\n"
            "94105\tCA\tSAN FRANCISCO\n");
  }

  BbsHelper helper;
};

TEST_F(CheckZipTest, SetsCityStateAndCountry) {
  ASSERT_TRUE(check_zip("94105", 2));
  EXPECT_EQ("San Francisco", helper.user()->city());
  EXPECT_EQ("CA", helper.user()->state());
  EXPECT_EQ("USA", helper.user()->country());
}

TEST_F(CheckZipTest, CityHasNoTrailingSpace) {
  ASSERT_TRUE(check_zip("90001", 2));
  EXPECT_EQ("Los Angeles", helper.user()->city());
}

// The 30th character is the space.
TEST_F(CheckZipTest, LongCity_CutAtASpace) {
  ASSERT_TRUE(check_zip("90002", 2));
  EXPECT_EQ("Abcdefghijklmnopqrstuvwxyzabc", helper.user()->city());
}
