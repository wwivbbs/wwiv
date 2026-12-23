/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                Copyright (C)2026, WWIV Software Services               */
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
#include "bbs/subedit.h"

#include "core/file.h"
#include "core/test/file_helper.h"
#include "gtest/gtest.h"
#include "sdk/net/net.h"
#include "sdk/net/subscribers.h"
#include "sdk/subxtr.h"

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using wwiv::sdk::fido::FidoAddress;

class FtnSubHostDisplayTest : public ::testing::Test {
protected:
  FtnSubHostDisplayTest() {
    net_.type = network_type_t::ftn;
    net_.name = "fidonet";
    net_.dir = helper_.TempDir();
    sn_.stype = "WEATHER";
    sn_.host = FTN_FAKE_OUTBOUND_NODE;
  }

  wwiv::core::test::FileHelper helper_;
  Network net_;
  subboard_network_data_t sn_;
};

TEST_F(FtnSubHostDisplayTest, ShowsUplinkFromSubscriberFile) {
  // //BE writes the host address to n<ECHOTAG>.net and never fills ftn_uplinks.
  ASSERT_TRUE(WriteFidoSubcriberFile(FilePath(net_.dir, "nWEATHER.net"), {FidoAddress("1:229/426")}));
  EXPECT_EQ("1:229/426", FtnSubHostDisplay(net_, sn_));
}

TEST_F(FtnSubHostDisplayTest, SubscriberFileWinsOverInMemoryUplinks) {
  ASSERT_TRUE(WriteFidoSubcriberFile(FilePath(net_.dir, "nWEATHER.net"), {FidoAddress("1:229/426")}));
  sn_.ftn_uplinks.emplace(FidoAddress("1:1/1"));
  EXPECT_EQ("1:229/426", FtnSubHostDisplay(net_, sn_));
}

TEST_F(FtnSubHostDisplayTest, FallsBackToInMemoryUplinks) {
  sn_.ftn_uplinks.emplace(FidoAddress("1:229/426"));
  EXPECT_EQ("1:229/426", FtnSubHostDisplay(net_, sn_));
}

TEST_F(FtnSubHostDisplayTest, NoUplinkShowsNone) {
  EXPECT_EQ("[-none-]", FtnSubHostDisplay(net_, sn_));
  // Displaying the host must not create an empty subscriber file.
  EXPECT_FALSE(File::Exists(FilePath(net_.dir, "nWEATHER.net")));
}

TEST_F(FtnSubHostDisplayTest, EmptySubscriberFileShowsNone) {
  ASSERT_TRUE(WriteFidoSubcriberFile(FilePath(net_.dir, "nWEATHER.net"), {}));
  EXPECT_EQ("[-none-]", FtnSubHostDisplay(net_, sn_));
}
