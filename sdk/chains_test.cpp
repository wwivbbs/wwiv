/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2019-2022, WWIV Software Services           */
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
#include "core/test/file_helper.h"

#include "sdk/chains.h"
#include "sdk/vardec.h"

using namespace wwiv::sdk;

TEST(ChainsTest, ExecMode_Operator) {
  auto t = chain_exec_mode_t::none; 
  ASSERT_EQ(chain_exec_mode_t::none, t++);
  ASSERT_EQ(chain_exec_mode_t::dos, t++);
  ASSERT_EQ(chain_exec_mode_t::fossil, t++);
  ASSERT_EQ(chain_exec_mode_t::stdio, t++);
  ASSERT_EQ(chain_exec_mode_t::netfoss, t++);
  ASSERT_EQ(chain_exec_mode_t::sock_port, t++);
  ASSERT_EQ(chain_exec_mode_t::sock_unix, t++);
  ASSERT_EQ(chain_exec_mode_t::sock_wwivfoss, t++);
  ASSERT_EQ(chain_exec_mode_t::none, t);
}

TEST(ChainsTest, ExecFlags_WWIVFoss) {
  const auto flags = Chains::to_exec_flags(chain_exec_mode_t::sock_wwivfoss);
  EXPECT_TRUE(flags & EFLAG_LISTEN_SOCK);
  EXPECT_TRUE(flags & EFLAG_WWIVFOSS);
  EXPECT_FALSE(Chains::to_exec_flags(chain_exec_mode_t::sock_port) & EFLAG_WWIVFOSS);
}

TEST(ChainsTest, ExecMode_WWIVFoss_JsonRoundTrip) {
  wwiv::core::test::FileHelper helper;
  {
    Chains c(helper.TempDir());
    chain_t ch{};
    ch.filename = "door.sh";
    ch.exec_mode = chain_exec_mode_t::sock_wwivfoss;
    ASSERT_TRUE(c.insert(0, ch));
    ASSERT_TRUE(c.Save());
  }
  Chains c(helper.TempDir());
  ASSERT_TRUE(c.Load());
  ASSERT_EQ(1, c.size());
  EXPECT_EQ(chain_exec_mode_t::sock_wwivfoss, c.at(0).exec_mode);
}

TEST(ChainsTest, ExecDir_Operator) {
  auto t = chain_exec_dir_t::bbs;
  ASSERT_EQ(chain_exec_dir_t::bbs, t++);
  ASSERT_EQ(chain_exec_dir_t::temp, t++);
  ASSERT_EQ(chain_exec_dir_t::bbs, t);
}

TEST(ChainsTest, Binary_Applies) {
  EXPECT_TRUE(Chains::binary_applies(chain_exec_mode_t::stdio));
  EXPECT_TRUE(Chains::binary_applies(chain_exec_mode_t::sock_port));
  EXPECT_TRUE(Chains::binary_applies(chain_exec_mode_t::sock_unix));
  EXPECT_TRUE(Chains::binary_applies(chain_exec_mode_t::sock_wwivfoss));
  EXPECT_FALSE(Chains::binary_applies(chain_exec_mode_t::none));
  EXPECT_FALSE(Chains::binary_applies(chain_exec_mode_t::fossil));
}

TEST(ChainsTest, Binary_ExecFlagsAndRoundTrip) {
  chain_t ch{};
  ch.exec_mode = chain_exec_mode_t::sock_port;
  EXPECT_FALSE(Chains::to_exec_flags(ch) & EFLAG_BINARY);
  ch.binary = true;
  EXPECT_TRUE(Chains::to_exec_flags(ch) & EFLAG_BINARY);
  EXPECT_TRUE(Chains::to_ansir(ch) & ansir_binary);

  wwiv::core::test::FileHelper helper;
  {
    Chains c(helper.TempDir());
    ASSERT_TRUE(c.insert(0, ch));
    ASSERT_TRUE(c.Save());
  }
  Chains c(helper.TempDir());
  ASSERT_TRUE(c.Load());
  ASSERT_EQ(1, c.size());
  EXPECT_TRUE(c.at(0).binary);
}
