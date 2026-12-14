/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2018-2022, WWIV Software Services             */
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
#include "gtest/gtest.h"
#include "core/log.h"
#include "core/stl.h"
#include <string>
#include <vector>

using namespace wwiv::core;

class TestAppender : public Appender {
public:
  TestAppender() : Appender() {}
  bool append(const std::string& message) override {
    log_lines.push_back(message);
    return true;
  }

  mutable std::vector<std::string> log_lines;
};

class LogTest : public ::testing::Test {
protected:
  void SetUp() override { 
    // Clear all of the loggers
    info = std::make_shared<TestAppender>();
    warning = std::make_shared<TestAppender>();
    Logger::config().log_to.clear();
    Logger::config().add_appender(LoggerLevel::info, info);
    Logger::config().add_appender(LoggerLevel::warning, warning); 

    timestamp.assign("2018-01-01 21:12:00,530 ");
    const auto fn = [this]() { return timestamp; };
    Logger::config().timestamp_fn_ = fn;
  }

  void TearDown() override { Logger::config().reset(); }

  std::shared_ptr<TestAppender> info;
  std::shared_ptr<TestAppender> warning;
  std::string timestamp;
};

TEST_F(LogTest, Smoke) {
  LOG(INFO) << "Hello World!";
  EXPECT_EQ(1, wwiv::stl::ssize(info->log_lines));
  EXPECT_EQ("2018-01-01 21:12:00,530 INFO  Hello World!", info->log_lines.front());
  EXPECT_TRUE(warning->log_lines.empty());
}

TEST_F(LogTest, LogIf) {
  LOG_IF(false, INFO) << "not logged";
  LOG_IF(true, INFO) << "logged";
  ASSERT_EQ(1, wwiv::stl::ssize(info->log_lines));
  EXPECT_EQ("2018-01-01 21:12:00,530 INFO  logged", info->log_lines.front());
}

// LOG_IF and CHECK used to expand to a bare `if`, so an `else` after them bound
// to the macro's `if` instead of the caller's.
TEST_F(LogTest, LogIf_ElseBindsToCallersIf) {
  auto else_taken = false;
  if (false)
    LOG_IF(true, INFO) << "not logged";
  else
    else_taken = true;
  EXPECT_TRUE(else_taken);
  EXPECT_TRUE(info->log_lines.empty());
}

TEST_F(LogTest, Check_ElseBindsToCallersIf) {
  auto else_taken = false;
  if (false)
    CHECK(true) << "not reached";
  else
    else_taken = true;
  EXPECT_TRUE(else_taken);
}

TEST_F(LogTest, Check_Passes) {
  const int one = 1;
  const int* p = &one;
  CHECK(p != nullptr) << "not logged";
  CHECK_EQ(2, 1 + 1) << "not logged";
  CHECK_NOTNULL(p);
  EXPECT_TRUE(info->log_lines.empty());
}

TEST(LogDeathTest, Check_Fails) {
  EXPECT_DEATH(CHECK(1 + 1 == 3) << "boom", "");
  EXPECT_DEATH(CHECK_EQ(2, 3), "");
}
