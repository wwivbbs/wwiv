/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2020-2022, WWIV Software Services           */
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

#include "core/ip_address.h"
#include <array>
#include <cstdint>
#include <sstream>
#include <string>

using namespace wwiv::core;

class IpAddressTest : public ::testing::Test {
public:
  IpAddressTest()  {}
};

TEST_F(IpAddressTest, Smoke_Home_V4) {
  auto o = ip_address::from_string("127.0.0.1");
  ASSERT_TRUE(o.has_value());
  const auto a = o.value();
  EXPECT_EQ("127.0.0.1", a.to_string());
}

// OS/2's TCP/IP stack has no IPv6, so ip_address handles only IPv4 there.
#ifdef __OS2__
TEST_F(IpAddressTest, V6_NotSupported_OS2) {
  EXPECT_FALSE(ip_address::from_string("::1").has_value());
}

TEST_F(IpAddressTest, V6_ToString_OS2) {
  std::array<uint8_t, 16> d{};
  d[15] = 1;  // ::1
  EXPECT_EQ("", ip_address(d).to_string());
}
#else
TEST_F(IpAddressTest, Smoke_Home_V6) {
  auto o = ip_address::from_string("::1");
  ASSERT_TRUE(o.has_value());
  const auto a = o.value();
  EXPECT_EQ("::1", a.to_string());
}
#endif  // __OS2__

TEST_F(IpAddressTest, Empty) {
  const auto e = ip_address();
  EXPECT_TRUE(e.empty());
}

TEST_F(IpAddressTest, Empty_NotEmpty) {
  auto o = ip_address::from_string("10.0.0.1");
  EXPECT_FALSE(o.value().empty());
}

TEST_F(IpAddressTest, Chevron) {
  auto o = ip_address::from_string("127.0.0.1");
  ASSERT_TRUE(o.has_value());
  std::ostringstream ss;
  ss << o.value();
  EXPECT_EQ("127.0.0.1", ss.str());
}

TEST_F(IpAddressTest, Equality) {
  const auto ip4 = ip_address::from_string("127.0.0.1").value();
  const auto ip4a = ip_address::from_string("127.0.0.1").value();
  const auto ip4dif = ip_address::from_string("10.0.0.1").value();
  EXPECT_EQ(ip4, ip4a);
  EXPECT_NE(ip4, ip4dif);

#ifndef __OS2__
  const auto ip6 = ip_address::from_string("::1").value();
  const auto ip6a = ip_address::from_string("::1").value();
  EXPECT_EQ(ip6, ip6a);
  EXPECT_NE(ip4, ip6);
#endif
}

TEST_F(IpAddressTest, FromBytes) {
  std::array<uint8_t, 16> d{};
  d[10] = 0xff;
  d[11] = 0xff;
  d[12] = 192;
  d[13] = 168;
  d[14] = 1;
  d[15] = 2;
  const ip_address a(d);
  EXPECT_FALSE(a.empty());
  EXPECT_EQ("192.168.1.2", a.to_string());
  EXPECT_EQ(a, ip_address::from_string("192.168.1.2").value());
}

TEST_F(IpAddressTest, ValueInitializedIsZero) {
  // ip_address() value-initializes, which zeroes all 16 bytes.
  EXPECT_EQ(ip_address(std::array<uint8_t, 16>{}), ip_address());
}

TEST_F(IpAddressTest, IsIpv4) {
  EXPECT_TRUE(ip_address::from_string("192.168.1.2")->is_ipv4());
#ifndef __OS2__
  EXPECT_TRUE(ip_address::from_string("::ffff:192.168.1.2")->is_ipv4());
  EXPECT_FALSE(ip_address::from_string("::1")->is_ipv4());
#endif
}

#ifndef __OS2__
TEST_F(IpAddressTest, Network) {
  const auto a = ip_address::from_string("2001:db8:1:2:ffff:4:5:6").value();
  EXPECT_EQ("2001:db8:1:2::", a.network(64).to_string());
  EXPECT_EQ("2001:db8:1:2:f000::", a.network(68).to_string());
  EXPECT_EQ("2001:db8:1:2:fe00::", a.network(71).to_string());
  EXPECT_EQ(a, a.network(128));
  EXPECT_EQ(ip_address(), a.network(0));
}
#endif
