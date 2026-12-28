/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                   Copyright (C)2023, WWIV Software Services            */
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

#include "core/net.h"
#include "core/socket_connection.h"
#include "core/socket_exceptions.h"
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#endif

using namespace std::chrono_literals;
using namespace wwiv::core;

class NetTest : public ::testing::Test {
public:
  NetTest() {}
};

TEST_F(NetTest, Rfc1918_In) {
  // 10.0.0.0/8 range
  ASSERT_TRUE(is_rfc1918_private_address("10.0.0.0"));
  ASSERT_TRUE(is_rfc1918_private_address("10.2.3.4"));
  ASSERT_TRUE(is_rfc1918_private_address("10.255.255.255"));
  
  // 172.16.0.0/12 range (16 contiguous Class B networks)
  ASSERT_TRUE(is_rfc1918_private_address("172.16.0.0"));
  ASSERT_TRUE(is_rfc1918_private_address("172.16.3.3"));
  ASSERT_TRUE(is_rfc1918_private_address("172.17.1.2"));
  ASSERT_TRUE(is_rfc1918_private_address("172.31.255.255"));
  
  // 192.168.0.0/16 range
  ASSERT_TRUE(is_rfc1918_private_address("192.168.0.0"));
  ASSERT_TRUE(is_rfc1918_private_address("192.168.12.34"));
  ASSERT_TRUE(is_rfc1918_private_address("192.168.255.255"));
}

TEST_F(NetTest, Rfc1918_Out) {
  // Just outside 10.0.0.0/8
  ASSERT_FALSE(is_rfc1918_private_address("9.255.255.255"));
  ASSERT_FALSE(is_rfc1918_private_address("11.0.0.0"));
  
  // Just outside 172.16.0.0/12
  ASSERT_FALSE(is_rfc1918_private_address("172.15.255.255")); // One below lower bound
  ASSERT_FALSE(is_rfc1918_private_address("172.32.0.0"));      // One above upper bound
  ASSERT_FALSE(is_rfc1918_private_address("172.59.191.140"));
  ASSERT_FALSE(is_rfc1918_private_address("172.255.255.255"));
  
  // Just outside 192.168.0.0/16
  ASSERT_FALSE(is_rfc1918_private_address("192.167.255.255"));
  ASSERT_FALSE(is_rfc1918_private_address("192.169.0.0"));
  ASSERT_FALSE(is_rfc1918_private_address("192.162.12.34"));
  
  // Other public addresses
  ASSERT_FALSE(is_rfc1918_private_address("1.2.3.4"));
  ASSERT_FALSE(is_rfc1918_private_address("8.8.8.8"));
  ASSERT_FALSE(is_rfc1918_private_address("127.0.0.1"));
}

TEST_F(NetTest, Rfc1918_Malformed) {
  ASSERT_FALSE(is_rfc1918_private_address(""));
  ASSERT_FALSE(is_rfc1918_private_address("1.2.3.4.5"));
  ASSERT_FALSE(is_rfc1918_private_address("Geddy Lee"));
}

TEST_F(NetTest, PrivateAddress) {
  EXPECT_TRUE(is_private_address("192.168.1.2"));
  EXPECT_FALSE(is_private_address("8.8.8.8"));
  EXPECT_TRUE(is_private_address("fc00::1"));
  EXPECT_TRUE(is_private_address("fdff:1:2::3"));
  EXPECT_TRUE(is_private_address("fe80::1"));
  EXPECT_TRUE(is_private_address("febf::1"));
  EXPECT_FALSE(is_private_address("fec0::1"));
  EXPECT_FALSE(is_private_address("fc::1"));
  EXPECT_FALSE(is_private_address("2001:db8::1"));
  EXPECT_FALSE(is_private_address("::1"));
  EXPECT_FALSE(is_private_address(""));
}

#ifndef _WIN32

namespace {
bool fd_is_open(int fd) { return fcntl(fd, F_GETFD) != -1 || errno != EBADF; }

std::pair<int, int> make_socketpair() {
  int sv[2]{-1, -1};
  EXPECT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM, 0, sv));
  return {sv[0], sv[1]};
}
} // namespace

TEST(SocketHandleTest, DefaultIsInvalid) {
  const SocketHandle h;
  EXPECT_FALSE(h);
  EXPECT_EQ(INVALID_SOCKET, h.get());
}

TEST(SocketHandleTest, ClosesOnDestruction) {
  auto [a, b] = make_socketpair();
  {
    const SocketHandle h(a);
    EXPECT_TRUE(h);
    EXPECT_TRUE(fd_is_open(a));
  }
  EXPECT_FALSE(fd_is_open(a));
  close(b);
}

TEST(SocketHandleTest, Release_DoesNotClose) {
  auto [a, b] = make_socketpair();
  {
    SocketHandle h(a);
    EXPECT_EQ(a, h.release());
    EXPECT_FALSE(h);
  }
  EXPECT_TRUE(fd_is_open(a));
  close(a);
  close(b);
}

TEST(SocketHandleTest, Move_TransfersOwnership) {
  auto [a, b] = make_socketpair();
  SocketHandle h1(a);
  SocketHandle h2(std::move(h1));
  EXPECT_FALSE(h1); // NOLINT(bugprone-use-after-move)
  EXPECT_EQ(a, h2.get());
  h1.reset(); // no-op, must not close a.
  EXPECT_TRUE(fd_is_open(a));
  h2.reset();
  EXPECT_FALSE(fd_is_open(a));
  close(b);
}

TEST(SocketHandleTest, MoveAssign_ClosesPrevious) {
  auto [a, b] = make_socketpair();
  SocketHandle ha(a);
  SocketHandle hb(b);
  ha = std::move(hb);
  EXPECT_FALSE(fd_is_open(a));
  EXPECT_TRUE(fd_is_open(b));
  EXPECT_EQ(b, ha.get());
}

TEST_F(NetTest, CreateListenSocket_IsCloseOnExec) {
  // Port 0 binds an ephemeral port.
  const SocketHandle h(CreateListenSocket(0));
  ASSERT_TRUE(h);
  const auto flags = fcntl(h.get(), F_GETFD);
  ASSERT_NE(-1, flags);
  EXPECT_TRUE(flags & FD_CLOEXEC);
}

namespace {

int port_of(SOCKET sock) {
  sockaddr_storage a{};
  socklen_t size = sizeof(a);
  EXPECT_EQ(0, getsockname(sock, reinterpret_cast<sockaddr*>(&a), &size));
  return ntohs(a.ss_family == AF_INET6 ? reinterpret_cast<sockaddr_in6*>(&a)->sin6_port
                                       : reinterpret_cast<sockaddr_in*>(&a)->sin_port);
}

} // namespace

TEST_F(NetTest, RemotePeer_IPv4) {
  const SocketHandle listener(CreateListenSocket(0));
  const auto conn = Connect("127.0.0.1", port_of(listener.get()));
  const SocketHandle s(accept(listener.get(), nullptr, nullptr));
  EXPECT_EQ("127.0.0.1", GetRemotePeerAddress(s.get()));
  EXPECT_TRUE(GetRemotePeerHostname(s.get()));
}

TEST_F(NetTest, RemotePeer_IPv6) {
  SocketHandle listener;
  std::unique_ptr<SocketConnection> conn;
  try {
    listener.reset(CreateListenSocket(0, ip_version_t::v6));
    conn = Connect("::1", port_of(listener.get()));
  } catch (const socket_error& e) {
    GTEST_SKIP() << "No IPv6 here: " << e.what();
  }
  const SocketHandle s(accept(listener.get(), nullptr, nullptr));
  EXPECT_EQ("::1", GetRemotePeerAddress(s.get()));
  EXPECT_TRUE(GetRemotePeerHostname(s.get()));
}

// So an IPv4 caller's socket is always a plain IPv4 one.
TEST_F(NetTest, CreateListenSocket_BothOnOnePort) {
  const SocketHandle v4(CreateListenSocket(0));
  try {
    const SocketHandle v6(CreateListenSocket(port_of(v4.get()), ip_version_t::v6));
    EXPECT_EQ(port_of(v4.get()), port_of(v6.get()));
  } catch (const socket_error& e) {
    GTEST_SKIP() << "No IPv6 here: " << e.what();
  }
}

TEST_F(NetTest, RemotePeer_NotAnIpSocket) {
  const auto [a, b] = make_socketpair();
  const SocketHandle ha(a), hb(b);
  EXPECT_FALSE(GetRemotePeerAddress(a));
}

static bool is_nonblocking(int fd) { return (fcntl(fd, F_GETFL) & O_NONBLOCK) != 0; }

TEST(SetBlockingModeTest, ClearsNonBlocking) {
  const auto [a, b] = make_socketpair();
  SocketHandle ha(a);
  SocketHandle hb(b);
  ASSERT_NE(-1, fcntl(a, F_SETFL, fcntl(a, F_GETFL) | O_NONBLOCK));
  ASSERT_TRUE(is_nonblocking(a));

  EXPECT_TRUE(SetBlockingMode(a));
  EXPECT_FALSE(is_nonblocking(a));
}

TEST(SocketConnectionTest, ResetToBlocking_RestoresBlockingOnExit) {
  const auto [a, b] = make_socketpair();
  SocketHandle ha(a);
  SocketHandle hb(b);
  ASSERT_FALSE(is_nonblocking(a));
  {
    SocketConnection conn(a, SocketConnection::ExitMode::RESET_TO_BLOCKING);
    EXPECT_TRUE(is_nonblocking(a));
  }
  EXPECT_TRUE(fd_is_open(a));
  EXPECT_FALSE(is_nonblocking(a));
}

TEST(WaitForInputTest, ReturnsTheOnesWithInput) {
  const auto [a, b] = make_socketpair();
  const auto [c, d] = make_socketpair();
  const SocketHandle ha(a), hb(b), hc(c), hd(d);
  const std::vector<SOCKET> socks{a, c};
  EXPECT_TRUE(WaitForInput(socks, 0ms)->empty());
  ASSERT_EQ(1, send(d, "x", 1, 0));
  EXPECT_EQ(std::vector<SOCKET>{c}, WaitForInput(socks, 1s));
}

TEST(WaitForInputTest, OtherSideClosed) {
  const auto [a, b] = make_socketpair();
  const SocketHandle ha(a);
  SocketHandle hb(b);
  hb.reset();
  EXPECT_EQ(std::vector<SOCKET>{a}, WaitForInput(std::vector<SOCKET>{a}, 1s));
}

TEST(WaitForInputTest, ClosedSocketIsAnError) {
  const auto [a, b] = make_socketpair();
  close(a);
  close(b);
  EXPECT_FALSE(WaitForInput(std::vector<SOCKET>{a}, 0ms));
}

// select can't be used for these.
TEST(WaitForInputTest, SocketPastFdSetsize) {
  const auto [a, b] = make_socketpair();
  const SocketHandle ha(a), hb(b);
  const SocketHandle high(fcntl(a, F_DUPFD, FD_SETSIZE));
  if (!high) {
    GTEST_SKIP() << "Not allowed that many files.";
  }
  ASSERT_GE(high.get(), FD_SETSIZE);
  ASSERT_EQ(1, send(b, "x", 1, 0));
  EXPECT_EQ(std::vector<SOCKET>{high.get()}, WaitForInput(std::vector<SOCKET>{high.get()}, 1s));
}

#endif // _WIN32
