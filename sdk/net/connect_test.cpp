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
#include "sdk/net/connect.h"

#include "gtest/gtest.h"

using namespace wwiv::sdk;

// Costs are dollars per minute, so most are under 1.
TEST(ConnectTest, ReadsFractionalCosts) {
  wwiv::core::test::FileHelper helper;
  helper.CreateTempFile("connect.net", "~1234567890\n@1\t2=0.00 3=0.10\n@3\t1=1.50 2=.01\n");
  const Connect connect(helper.TempDir());
  const auto& nodes = connect.node_config();
  ASSERT_EQ(2u, nodes.size());
  const auto& n1 = nodes.at(1);
  ASSERT_EQ(2u, n1.cost.size());
  EXPECT_EQ(3, n1.connect[1]);
  EXPECT_EQ(0.0f, n1.cost[0]);
  EXPECT_FLOAT_EQ(0.10f, n1.cost[1]);
  const auto& n3 = nodes.at(3);
  EXPECT_FLOAT_EQ(1.50f, n3.cost[0]);
  EXPECT_FLOAT_EQ(0.01f, n3.cost[1]);
}
