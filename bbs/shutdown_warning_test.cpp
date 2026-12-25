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
#include "bbs/bbs_helper.h"
#include "bbs/shutdown_warning.h"
#include "bbs/utility.h"
#include "common/common_events.h"
#include "common/full_screen.h"
#include "common/input.h"
#include "common/output.h"
#include "core/eventbus.h"
#include "core/scope_exit.h"
#include "sdk/shutdown_time.h"
#include "gtest/gtest.h"
#include <chrono>
#include <optional>
#include <string>

using namespace std::chrono_literals;
using namespace wwiv::bbs;
using namespace wwiv::common;
using std::chrono::system_clock;

namespace {

const auto kNow = system_clock::from_time_t(1800000000);

bool Mentions(const std::optional<std::string>& s, const std::string& what) {
  return s && s->find(what) != std::string::npos;
}

} // namespace

TEST(ShutdownWarningTest, None) {
  ShutdownWarning w;
  EXPECT_FALSE(w.seconds_left(kNow));
  EXPECT_FALSE(w.warning(kNow));
}

TEST(ShutdownWarningTest, WarnsAtOnceAndNearTheEnd) {
  ShutdownWarning w;
  w.set(kNow + 30s);
  EXPECT_TRUE(Mentions(w.warning(kNow), "in 30 seconds"));
  EXPECT_FALSE(w.warning(kNow + 1s));
  EXPECT_FALSE(w.warning(kNow + 14s));
  EXPECT_TRUE(Mentions(w.warning(kNow + 15s), "in 15 seconds"));
  EXPECT_FALSE(w.warning(kNow + 16s));
  EXPECT_EQ(1, w.seconds_left(kNow + 29500ms));
  EXPECT_EQ(0, w.seconds_left(kNow + 30s));
  EXPECT_EQ(0, w.seconds_left(kNow + 1h));
}

TEST(ShutdownWarningTest, LongWait) {
  ShutdownWarning w;
  w.set(kNow + 10min);
  EXPECT_TRUE(Mentions(w.warning(kNow), "in 10 minutes"));
  EXPECT_FALSE(w.warning(kNow + 4min));
  EXPECT_TRUE(Mentions(w.warning(kNow + 5min), "in 5 minutes"));
  EXPECT_FALSE(w.warning(kNow + 6min));
  EXPECT_TRUE(Mentions(w.warning(kNow + 9min), "in 60 seconds"));
  // Away (in a door, say) when a warning was due: only the latest is shown.
  EXPECT_TRUE(Mentions(w.warning(kNow + 9min + 50s), "in 10 seconds"));
  EXPECT_FALSE(w.warning(kNow + 9min + 51s));
}

// wwivd repeats the time each second.
TEST(ShutdownWarningTest, SameTimeAgain) {
  ShutdownWarning w;
  w.set(kNow + 30s);
  EXPECT_TRUE(w.warning(kNow));
  w.set(kNow + 30s);
  EXPECT_FALSE(w.warning(kNow + 1s));
}

// In a full screen view, only the command line may change.
TEST(ShutdownWarningTest, FullScreenView) {
  BbsHelper helper;
  helper.SetUp();
  EXPECT_FALSE(bout.show_notice("hello"));
  FullScreenView fs(bout, bin, 4, 80, 24);
  auto moved_back = false;
  {
    ScopedNotices notices(fs, [&] { moved_back = true; });
    EXPECT_FALSE(notices.shown());
    EXPECT_TRUE(bout.show_notice("Shutting down"));
    EXPECT_TRUE(notices.shown());
    EXPECT_TRUE(moved_back);
  }
  EXPECT_FALSE(bout.show_notice("hello"));
}

// A caller sitting at the pause prompt has to be warned and logged off too.
TEST(ShutdownWarningPauseTest, PausePromptChecks) {
  static BbsHelper* waiting = nullptr;
  [[maybe_unused]] static const auto registered = [] {
    wwiv::core::bus().add_handler<wwiv::common::CheckForShutdownEvent>([] {
      if (waiting) {
        waiting->sess().hangup(true);
        bout.sess().hangup(true);
      }
    });
    return true;
  }();
  BbsHelper helper;
  helper.SetUp();
  waiting = &helper;
  auto at_exit = wwiv::core::finally([] { waiting = nullptr; });
  bout.pausescr();
  EXPECT_TRUE(helper.sess().hangup());
}
