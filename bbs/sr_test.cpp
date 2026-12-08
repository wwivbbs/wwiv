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
#include "bbs/sr.h"

#include "bbs/bbs_helper.h"
#include "sdk/protocols.h"

#include "gtest/gtest.h"
#include <string>

using wwiv::sdk::Protocols;

// The protocol menu, with only the built-in protocols configured.
class GetProtocolTest : public ::testing::Test {
protected:
  void SetUp() override { helper.SetUp(); }

  int pick(xfertype xt, const std::string& keys) {
    helper.io()->push_local_keys(keys);
    return get_protocol(xt);
  }

  BbsHelper helper{};
};

TEST_F(GetProtocolTest, Quit_Aborts) { EXPECT_EQ(-1, pick(xfertype::xf_down, "Q")); }

// "[0] Don't Transfer" skips the file without aborting (it returned -1,
// like Q, from 2020 on).
TEST_F(GetProtocolTest, Zero_DontTransfer) { EXPECT_EQ(0, pick(xfertype::xf_down, "0")); }

TEST_F(GetProtocolTest, PicksProtocolByKey) {
  EXPECT_EQ(6, pick(xfertype::xf_down, "Z"));
  EXPECT_EQ(Protocols::kBatch, pick(xfertype::xf_down, "B"));
  EXPECT_EQ(1, pick(xfertype::xf_down, "A"));
}

// ASCII is only offered for downloads.
TEST_F(GetProtocolTest, Ascii_NotForUploads) {
  EXPECT_FALSE(ok_prot(1, xfertype::xf_up));
  EXPECT_TRUE(ok_prot(1, xfertype::xf_down));
}

// INTERNALZMODEM = N in wwiv.ini turns off the built-in Zmodem.
TEST_F(GetProtocolTest, InternalZmodem_Off) {
  EXPECT_TRUE(ok_prot(6, xfertype::xf_down));
  EXPECT_TRUE(ok_prot(6, xfertype::xf_down_batch));
  a()->set_use_internal_zmodem(false);
  EXPECT_FALSE(ok_prot(6, xfertype::xf_down));
  EXPECT_FALSE(ok_prot(6, xfertype::xf_up));
  EXPECT_FALSE(ok_prot(6, xfertype::xf_down_batch));
  EXPECT_TRUE(ok_prot(4, xfertype::xf_down));  // Ymodem
}

// The default protocol can be cleared with 0, as the defaults menu says.
TEST_F(GetProtocolTest, Zero_ClearsDefaultViaCaller) {
  helper.user()->default_protocol(6);
  const auto i = pick(xfertype::xf_down, "0");
  ASSERT_GE(i, 0);
  helper.user()->default_protocol(i);
  EXPECT_EQ(0, helper.user()->default_protocol());
}

// ASCII just prints the file, so it works without a remote caller (at the
// local console) as well; the other built-in protocols need one.
TEST_F(GetProtocolTest, AsciiSend_LocalConsole) {
  const auto path = helper.files().CreateTempFile("ascii.txt", "Hello ASCII");
  helper.io()->Clear();
  auto sent = false;
  auto percent = 0.0;
  transfer_file(1, path, &sent, &percent, true);
  EXPECT_TRUE(sent);
  EXPECT_NE(std::string::npos, helper.io()->captured().find("Hello ASCII"));
}
