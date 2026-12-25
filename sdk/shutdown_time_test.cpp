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
#include "core/file.h"
#include "core/textfile.h"
#include "sdk/sdk_helper.h"
#include "sdk/shutdown_time.h"
#include "gtest/gtest.h"
#include <chrono>
#include <filesystem>

using namespace wwiv::core;
using namespace wwiv::sdk;
using std::chrono::system_clock;

class ShutdownTimeTest : public testing::Test {
protected:
  ShutdownTimeTest() {
    helper.config().scratch_format("scratch%n");
    std::filesystem::create_directories(dir());
  }
  std::filesystem::path dir() const { return helper.config().scratch_dir(2); }
  SdkHelper helper;
};

TEST_F(ShutdownTimeTest, TakenOnce) {
  const auto when = system_clock::from_time_t(1800000000);
  ASSERT_TRUE(WriteShutdownTime(helper.config(), 2, when));
  EXPECT_EQ(when, TakeShutdownTime(dir()));
  EXPECT_FALSE(TakeShutdownTime(dir()));
}

// Rounded up, so a caller doesn't get less time than they were told.
TEST_F(ShutdownTimeTest, PartOfASecond) {
  const auto when = system_clock::from_time_t(1800000000);
  ASSERT_TRUE(WriteShutdownTime(helper.config(), 2, when + std::chrono::milliseconds(1)));
  EXPECT_EQ(when + std::chrono::seconds(1), TakeShutdownTime(dir()));
}

TEST_F(ShutdownTimeTest, Removed) {
  ASSERT_TRUE(WriteShutdownTime(helper.config(), 2, system_clock::now()));
  RemoveShutdownTime(helper.config(), 2);
  EXPECT_FALSE(TakeShutdownTime(dir()));
}

TEST_F(ShutdownTimeTest, NotATime) {
  {
    TextFile f(FilePath(dir(), SHUTDOWN_WWIV), "wt");
    f.WriteLine("soon");
  }
  EXPECT_FALSE(TakeShutdownTime(dir()));
  EXPECT_FALSE(File::Exists(FilePath(dir(), SHUTDOWN_WWIV)));
}

TEST_F(ShutdownTimeTest, NoScratchDirectory) {
  EXPECT_FALSE(WriteShutdownTime(helper.config(), 3, system_clock::now()));
}
