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
#include "core/net.h"
#include "core/os.h"
#include "core/test/file_helper.h"
#include "fmt/format.h"
#include "sdk/config.h"
#include "sdk/shutdown_time.h"
#include "sdk/wwivd_config.h"
#include "wwivd/node_manager.h"
#include "wwivd/sessions.h"
#include "wwivd/shutdown.h"
#include "wwivd/wwivd.h"
#include "gtest/gtest.h"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

using namespace std::chrono;
using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::wwivd;

namespace {

/** Runs a command as node 1 of a WWIV BBS. */
class WarnAndWaitTest : public testing::Test {
protected:
  WarnAndWaitTest() {
    config_.scratch_format("scratch%n");
    std::filesystem::create_directories(scratch());
    wwivd_matrix_entry_t b{};
    b.name = "TEST";
    b.start_node = 1;
    b.end_node = 1;
    b.wwiv_bbs = true;
    c_.bbses.push_back(b);
    c_.shutdown_grace_seconds = 5;
    nodes_["TEST"] = std::make_shared<NodeManager>(config_, b);
  }

  std::filesystem::path scratch() const { return config_.scratch_dir(1); }

  void start_node(const std::string& cmd) {
    ASSERT_EQ(1, nodes_["TEST"]->AcquireNode("1.2.3.4"));
    ASSERT_TRUE(sessions_.start([this, cmd] {
      ExecCommandAndWait(c_, *nodes_["TEST"], cmd, "[test] ", 1, SocketHandle{}, {}, &sessions_);
      nodes_["TEST"]->ReleaseNode(1);
    }));
    const auto end = steady_clock::now() + 10s;
    while (sessions_.children() == 0 && steady_clock::now() < end) {
      wwiv::os::sleep_for(5ms);
    }
    ASSERT_EQ(1u, sessions_.children());
  }

  /** Runs WarnAndWait and returns how long it took. */
  milliseconds wait(const std::function<bool()>& hurry = [] { return false; }) {
    const auto start = steady_clock::now();
    WarnAndWait(config_, c_, nodes_, sessions_, hurry, 0ms);
    return duration_cast<milliseconds>(steady_clock::now() - start);
  }

  wwiv::core::test::FileHelper helper_;
  Config config_{helper_.TempDir(), config_t{}};
  wwivd_config_t c_{};
  std::map<const std::string, std::shared_ptr<NodeManager>> nodes_;
  Sessions sessions_{100ms};
};

} // namespace

TEST_F(WarnAndWaitTest, NobodyOnline) {
  EXPECT_LT(wait(), 1s);
  EXPECT_TRUE(sessions_.draining());
  EXPECT_FALSE(sessions_.stopping());
}

// The node is told, and wwivd goes on as soon as it exits.
TEST_F(WarnAndWaitTest, NodeIsTold) {
  start_node(fmt::format("until [ -e '{}' ]; do sleep 0.05; done",
                         (scratch() / SHUTDOWN_WWIV).string()));
  EXPECT_LT(wait(), 4s);
  EXPECT_EQ(0u, sessions_.children());
  // The next BBS on this node mustn't find it.
  EXPECT_FALSE(TakeShutdownTime(scratch()));
}

// A BBS that's starting empties its scratch directory, so it's told again.
TEST_F(WarnAndWaitTest, NodeIsToldAgain) {
  const auto file = (scratch() / SHUTDOWN_WWIV).string();
  start_node(fmt::format("until [ -e '{0}' ]; do sleep 0.05; done; rm '{0}'; "
                         "until [ -e '{0}' ]; do sleep 0.05; done",
                         file));
  EXPECT_LT(wait(), 4s);
  EXPECT_EQ(0u, sessions_.children());
}

// A caller on @telnet: or at wwivd's menu has a thread, but no child.
TEST_F(WarnAndWaitTest, CallerWithoutAChild) {
  std::atomic<bool> done{false};
  ASSERT_TRUE(sessions_.start([&done] {
    wwiv::os::sleep_for(500ms);
    done = true;
  }));
  EXPECT_LT(wait(), 4s);
  EXPECT_TRUE(done);
}

TEST_F(WarnAndWaitTest, NodeThatStaysOn) {
  c_.shutdown_grace_seconds = 1;
  start_node("sleep 30");
  EXPECT_GE(wait(), 1s);
  // Hanging it up is left to Sessions::stop().
  EXPECT_EQ(1u, sessions_.children());
}

TEST_F(WarnAndWaitTest, Hurry) {
  start_node("sleep 30");
  EXPECT_LT(wait([] { return true; }), 1s);
}

TEST_F(WarnAndWaitTest, NoGrace) {
  c_.shutdown_grace_seconds = 0;
  start_node("sleep 30");
  EXPECT_LT(wait(), 1s);
}
