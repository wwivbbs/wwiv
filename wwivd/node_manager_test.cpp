/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2018-2022, WWIV Software Services         */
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
#include "core/test/file_helper.h"
#include "sdk/config.h"
#include "sdk/wwivd_config.h"
#include "wwivd/node_manager.h"

#include "gtest/gtest.h"
#include <optional>
#include <string>

using namespace wwiv::sdk;
using namespace wwiv::wwivd;

namespace {

class NodeManagerNodesTest : public testing::Test {
protected:
  static wwivd_matrix_entry_t bbs(int start, int end) {
    wwivd_matrix_entry_t b{};
    b.name = "TEST";
    b.start_node = start;
    b.end_node = end;
    b.wwiv_bbs = false;
    return b;
  }

  wwiv::core::test::FileHelper helper_;
  const Config config_{helper_.TempDir(), config_t{}};
};

} // namespace

TEST_F(NodeManagerNodesTest, GivesOutEachNodeOnce) {
  NodeManager nodes(config_, bbs(2, 3));
  EXPECT_EQ(2, nodes.total_nodes());
  EXPECT_EQ(0, nodes.nodes_used());
  EXPECT_EQ(2, nodes.AcquireNode("1.1.1.1"));
  EXPECT_EQ(3, nodes.AcquireNode("2.2.2.2"));
  EXPECT_EQ(std::nullopt, nodes.AcquireNode("3.3.3.3"));
  EXPECT_EQ(2, nodes.nodes_used());
  EXPECT_EQ("2.2.2.2", nodes.status_for_copy(3).peer);

  EXPECT_TRUE(nodes.ReleaseNode(2));
  EXPECT_EQ(1, nodes.nodes_used());
  EXPECT_EQ(2, nodes.AcquireNode("3.3.3.3"));
}

TEST_F(NodeManagerNodesTest, ReleaseNeedsAnAcquiredNode) {
  NodeManager nodes(config_, bbs(1, 1));
  EXPECT_FALSE(nodes.ReleaseNode(1));
  EXPECT_FALSE(nodes.ReleaseNode(9));
  ASSERT_EQ(1, nodes.AcquireNode("1.1.1.1"));
  EXPECT_TRUE(nodes.ReleaseNode(1));
  EXPECT_FALSE(nodes.ReleaseNode(1));
}

TEST_F(NodeManagerNodesTest, StatusLines) {
  NodeManager nodes(config_, bbs(1, 2));
  ASSERT_EQ(1, nodes.AcquireNode("1.1.1.1"));
  nodes.set_node(1, ConnectionType::SSH, "Connected: 1.1.1.1");
  const auto lines = nodes.status_lines();
  ASSERT_EQ(2u, lines.size());
  EXPECT_EQ("TEST Node #1 Connected: 1.1.1.1 [SSH]", lines[0]);
  EXPECT_EQ("TEST Node #2 Waiting for Call", lines[1]);
}

TEST_F(NodeManagerNodesTest, BinkpHasOneNode) {
  NodeManager nodes(config_, ConnectionType::BINKP);
  EXPECT_EQ(0, nodes.AcquireNode("1.1.1.1"));
  EXPECT_EQ(std::nullopt, nodes.AcquireNode("1.1.1.1"));
}

TEST(ConcurrentConnectionsTest, LimitsEachPeer) {
  ConcurrentConnections c(2);
  EXPECT_TRUE(c.acquire("1.1.1.1"));
  EXPECT_TRUE(c.acquire("1.1.1.1"));
  EXPECT_FALSE(c.acquire("1.1.1.1"));
  EXPECT_TRUE(c.acquire("2.2.2.2"));
  c.release("1.1.1.1");
  EXPECT_TRUE(c.acquire("1.1.1.1"));
  EXPECT_FALSE(c.acquire("1.1.1.1"));
}

// A release too many doesn't let a peer over the limit.
TEST(ConcurrentConnectionsTest, ExtraRelease) {
  ConcurrentConnections c(1);
  c.release("1.1.1.1");
  EXPECT_TRUE(c.acquire("1.1.1.1"));
  EXPECT_FALSE(c.acquire("1.1.1.1"));
}

#ifndef __OS2__
TEST(ConcurrentConnectionsTest, IPv6CountsTheNetwork) {
  ConcurrentConnections c(1);
  EXPECT_TRUE(c.acquire("2001:db8:1:2::1"));
  EXPECT_FALSE(c.acquire("2001:db8:1:2::2"));
  EXPECT_TRUE(c.acquire("2001:db8:1:3::1"));
  c.release("2001:db8:1:2::1");
  EXPECT_TRUE(c.acquire("2001:db8:1:2::2"));
}

// The computers on a LAN share a /64, but each is its own caller.
TEST(ConcurrentConnectionsTest, IPv6PrivateCountsTheAddress) {
  ConcurrentConnections c(1);
  for (const std::string net : {"fd00:1::", "fe80::"}) {
    EXPECT_TRUE(c.acquire(net + "a"));
    EXPECT_FALSE(c.acquire(net + "a"));
    EXPECT_TRUE(c.acquire(net + "b"));
    c.release(net + "a");
    EXPECT_TRUE(c.acquire(net + "a"));
    EXPECT_FALSE(c.acquire(net + "b"));
  }
}
#endif
