/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */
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
#include "gtest/gtest.h"

#include "core/net.h"
#include "core/os.h"
#include "wwivd/irc_connection.h"

#include <chrono>
#include <stop_token>
#include <string>
#include <thread>

#ifdef _WIN32
#include <WinSock2.h>
#endif

using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::wwivd;

// A server that accepts connections (the system does that) but never says anything.
class IrcConnectionTest : public testing::Test {
protected:
  void SetUp() override {
    ASSERT_TRUE(InitializeSockets());
    server.reset(CreateListenSocket(0));
    ASSERT_TRUE(server);
    sockaddr_in addr{};
    socklen_t len = sizeof(addr);
    ASSERT_EQ(0, getsockname(server.get(), reinterpret_cast<sockaddr*>(&addr), &len));
    config.server = "127.0.0.1";
    config.port = ntohs(addr.sin_port);
  }

  SocketHandle server;
  irc_bridge_config_t config;
  std::stop_source stop;
};

TEST_F(IrcConnectionTest, Plain) {
  config.tls = false;
  const auto connection = connect_irc(config, stop.get_token());
  ASSERT_TRUE(connection) << connection.error();
  EXPECT_EQ("", (*connection)->receive().value_or("closed"));
}

TEST_F(IrcConnectionTest, StoppedBeforeItConnects) {
  config.tls = false;
  stop.request_stop();
  EXPECT_FALSE(connect_irc(config, stop.get_token()));
}

#ifdef WWIVD_HAS_TLS
// Stopping wwivd waits for this.
TEST_F(IrcConnectionTest, StoppedInTheHandshake) {
  config.tls = true;
  std::jthread stopper([this] {
    wwiv::os::sleep_for(300ms);
    stop.request_stop();
  });
  const auto start = std::chrono::steady_clock::now();
  EXPECT_FALSE(connect_irc(config, stop.get_token()));
  EXPECT_LT(std::chrono::steady_clock::now() - start, 5s);
}
#endif

#ifdef _WIN32
TEST(IrcCertTest, Windows_RefusesWhatIsntACertificate) {
  EXPECT_NE("", check_cert_with_windows({}, "example.com"));
  EXPECT_NE("", check_cert_with_windows({"junk"}, "example.com"));
}
#endif
