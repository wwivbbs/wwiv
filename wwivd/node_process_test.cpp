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
#include "wwivd/node_process.h"

#include "gtest/gtest.h"
#include <string>

using namespace wwiv::wwivd;

TEST(NodeSemaphoreTextTest, RoundTrip) {
  const auto text =
      NodeSemaphoreText("[12] ", "1.2.3.4", node_process_t{345, 678901234567ull, "6d3f-boot-id"});
  EXPECT_EQ(0u, text.find("Created by pid: [12] \nremote peer: 1.2.3.4\n")) << text;
  const auto p = ParseNodeSemaphoreText(text);
  ASSERT_TRUE(p);
  EXPECT_EQ(345, p->pid);
  EXPECT_EQ(678901234567ull, p->start_time);
  EXPECT_EQ("6d3f-boot-id", p->boot_id);
}

// Written before the node's process started, or by an older wwivd.
TEST(NodeSemaphoreTextTest, NoProcess) {
  EXPECT_FALSE(ParseNodeSemaphoreText(NodeSemaphoreText("[12] ", "1.2.3.4", std::nullopt)));
  EXPECT_FALSE(ParseNodeSemaphoreText("Created by pid: [12] \nremote peer: 1.2.3.4"));
  EXPECT_FALSE(ParseNodeSemaphoreText(""));
}

TEST(NodeSemaphoreTextTest, Garbage) {
  EXPECT_FALSE(ParseNodeSemaphoreText("node pid: abc\n"));
  EXPECT_FALSE(ParseNodeSemaphoreText("node pid: -5\n"));
  // No start time: the pid alone.
  const auto p = ParseNodeSemaphoreText("node pid: 42\r\nnode started: x\r\n");
  ASSERT_TRUE(p);
  EXPECT_EQ(42, p->pid);
  EXPECT_EQ(0u, p->start_time);
}
