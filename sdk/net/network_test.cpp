/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2014-2022, WWIV Software Services               */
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

#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/net/net.h"
#include "sdk/net/networks.h"
#include "sdk/sdk_helper.h"
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace std;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

class NetworkTest : public testing::Test {
public:
  NetworkTest() {
    EXPECT_TRUE(CreateNetworksDat({ "one", "two" }));
    networks_.reset(new Networks(helper.config()));
    EXPECT_TRUE(networks_->IsInitialized());
  }

  void SetUp() override {
  }

  [[nodiscard]] bool CreateNetworksDat(std::vector<std::string> names) const {
    std::clog << "Writing NETWORK.DAT to: " << helper.datadir() << std::endl;
    File file(FilePath(helper.datadir(), NETWORKS_DAT));
    if (!file.Open(File::modeBinary|File::modeWriteOnly|File::modeCreateFile, File::shareDenyNone)) {
      return false;
    }
  
    uint16_t sysnum = 1;
    for (const auto& name : names) {
      const auto& dir = name;
      net_networks_rec_disk rec{};
      to_char_array(rec.name, name);
      to_char_array(rec.dir, dir);
      rec.sysnum = sysnum++;
      file.Write(&rec, sizeof(net_networks_rec_disk));
    }

    return true;
  }

  [[nodiscard]] Networks& test_networks() const { return *networks_; }

  SdkHelper helper;
  unique_ptr<Networks> networks_;
};

TEST_F(NetworkTest, Networks_At) {
  const auto& n = test_networks();

  EXPECT_EQ("two", n.at(1).name);
  EXPECT_EQ("two", n.at("two").name);
}

TEST_F(NetworkTest, Networks_Bracket) {
  const auto& n = test_networks();

  EXPECT_EQ("two", n[1].name);
  EXPECT_EQ("two", n["two"].name);
}

TEST_F(NetworkTest, Networks_Dir) {
  const auto& n = test_networks();

  const std::string expected_two_dir = "two";
  EXPECT_EQ(expected_two_dir, n.at(1).dir);
  EXPECT_EQ(expected_two_dir, n.at("two").dir);
  EXPECT_EQ(expected_two_dir, n[1].dir);
  EXPECT_EQ(expected_two_dir, n["two"].dir);
}

TEST_F(NetworkTest, Networks_NetworkNumber) {
  const auto& n = test_networks();

  EXPECT_EQ(0, n.network_number("one"));
  EXPECT_EQ(1, n.network_number("two"));
  EXPECT_EQ(-1, n.network_number("not-here"));
}

TEST_F(NetworkTest, Networks_Contains) {
  const auto& n = test_networks();

  EXPECT_TRUE(n.contains("one"));
  EXPECT_FALSE(n.contains("foo"));
}

// A networks.json written before indent_quotes existed has no
// "indent_quotes" key, and must load with indent_quotes off (0).
TEST(NetworkJsonTest, FidoIndentQuotesDefaultsOffWhenMissing) {
  SdkHelper helper;
  const std::string json = R"({
    "version": 0,
    "networks": [
      {"type": "fido", "name": "fidonet", "dir": "nets/fidonet/", "sysnum": 0,
       "fido": {"fido_address": "1:3634/12", "allow_any_pipe_codes": false}},
      {"type": "fido", "name": "fsxnet", "dir": "nets/fsxnet/", "sysnum": 0,
       "fido": {"fido_address": "21:1/100", "indent_quotes": 1}},
      {"type": "fido", "name": "othernet", "dir": "nets/othernet/", "sysnum": 0,
       "fido": {"fido_address": "99:1/1", "indent_quotes": 2}}
    ]
  })";
  TextFile tf(FilePath(helper.datadir(), "networks.json"), "wt");
  ASSERT_TRUE(tf.IsOpen());
  tf.Write(json);
  tf.Close();

  Networks networks(helper.config());
  ASSERT_TRUE(networks.IsInitialized());
  ASSERT_EQ(3, networks.size());
  EXPECT_EQ(0, networks.at("fidonet").fido.indent_quotes);
  EXPECT_FALSE(networks.at("fidonet").fido.allow_any_pipe_codes);
  EXPECT_EQ(1, networks.at("fsxnet").fido.indent_quotes);
  EXPECT_EQ(2, networks.at("othernet").fido.indent_quotes);
}

// The first version of this mod stored indent_quotes as a bool, so an
// existing networks.json can have "indent_quotes": true.  Record what
// loading that into the int field does.
TEST(NetworkJsonTest, FidoIndentQuotesLegacyBoolTrue) {
  SdkHelper helper;
  const std::string json = R"({
    "version": 0,
    "networks": [
      {"type": "fido", "name": "fidonet", "dir": "nets/fidonet/", "sysnum": 0,
       "fido": {"fido_address": "1:3634/12", "indent_quotes": true}}
    ]
  })";
  TextFile tf(FilePath(helper.datadir(), "networks.json"), "wt");
  ASSERT_TRUE(tf.IsOpen());
  tf.Write(json);
  tf.Close();

  Networks networks(helper.config());
  ASSERT_TRUE(networks.IsInitialized());
  // The networks.json still loads, but SERIALIZE ignores the boolean value,
  // so indent_quotes keeps its default of 0 (off).  Saving from wwivconfig
  // writes it back as a number.
  ASSERT_EQ(1, networks.size());
  EXPECT_EQ(0, networks.at("fidonet").fido.indent_quotes);
}
