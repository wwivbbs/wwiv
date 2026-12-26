/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2026, WWIV Software Services                  */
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
#include "core/socket_connection.h"
#include "wwivd/proxy.h"
#include <chrono>
#include <string>
#include <thread>

using namespace std::chrono_literals;
using namespace std::string_literals;
using namespace wwiv::core;
using namespace wwiv::wwivd;

namespace {

/** "protocol user|host|port", or "invalid". */
std::string parse(const std::string& cmd) {
  const auto t = ParseProxyTarget(cmd);
  if (!t) {
    return "invalid";
  }
  return (t->protocol == proxy_protocol_t::rlogin ? "rlogin " : "telnet ") + t->user + "|" +
         t->host + "|" + std::to_string(t->port);
}

} // namespace

TEST(ProxyTargetTest, Parse) {
  EXPECT_EQ("telnet |example.com|23", parse("@telnet:example.com"));
  EXPECT_EQ("telnet |localhost|2300", parse("@telnet:localhost:2300"));
  EXPECT_EQ("rlogin |localhost|513", parse("@rlogin:localhost"));
  EXPECT_EQ("rlogin guest|localhost|2513", parse("@rlogin:guest@localhost:2513"));
}

TEST(ProxyTargetTest, Parse_IPv6) {
  EXPECT_EQ("telnet |::1|23", parse("@telnet:::1"));
  EXPECT_EQ("telnet |::1|23", parse("@telnet:[::1]"));
  EXPECT_EQ("telnet |::1|2300", parse("@telnet:[::1]:2300"));
  EXPECT_EQ("rlogin guest|2001:db8::5|513", parse("@rlogin:guest@2001:db8::5"));
}

TEST(ProxyTargetTest, Parse_Invalid) {
  for (const auto* cmd : {"bbs -XT", "@telnet:", "@rlogin:guest@", "@telnet:host:", "@telnet:host:x",
                          "@telnet:host:23x", "@telnet:host:0", "@telnet:host:65536",
                          "@telnet:[::1", "@telnet:[::1]23"}) {
    EXPECT_EQ("invalid", parse(cmd)) << cmd;
  }
}

TEST(ProxyTest, RloginHandshake) {
  EXPECT_EQ("\0\0\0ansi/115200\0"s, RloginHandshake(""));
  EXPECT_EQ("\0guest\0guest\0ansi/115200\0"s, RloginHandshake("guest"));
}

TEST(TelnetToRawTest, PlainText) {
  TelnetToRaw t;
  const auto r = t.FromCaller("hello");
  EXPECT_EQ("hello", r.data);
  EXPECT_EQ("", r.reply);
}

// Telnet sends the Enter key as CR LF or CR NUL.
TEST(TelnetToRawTest, Enter) {
  TelnetToRaw t;
  EXPECT_EQ("a\rb\rc\rd", t.FromCaller("a\r\nb\r\0c\rd"s).data);
  EXPECT_EQ("a\r", t.FromCaller("a\r").data);
  EXPECT_EQ("b", t.FromCaller("\nb").data);
}

TEST(TelnetToRawTest, Binary) {
  TelnetToRaw t;
  EXPECT_EQ("", t.FromCaller("\xff\xfb\0"s).reply);
  EXPECT_EQ("a\r\nb\r\0c"s, t.FromCaller("a\r\nb\r\0c"s).data);
  EXPECT_EQ("", t.FromCaller("\xff\xfc\0"s).reply);
  EXPECT_EQ("a\rb", t.FromCaller("a\r\nb").data);
}

TEST(TelnetToRawTest, Commands) {
  TelnetToRaw t;
  // Answers to what we asked for need none; everything else is refused.
  EXPECT_EQ("", t.FromCaller("\xff\xfd\x01\xff\xfd\x03\xff\xfd\0"s).reply);
  const auto r = t.FromCaller("a\xff\xfb\x1f"
                              "b\xff\xfd\x18"
                              "c\xff\xfa\x18\x01x\xff\xff\xff\xf0"
                              "d\xff\xf1"
                              "e\xff\xff"
                              "f");
  EXPECT_EQ("abcde\xff"
            "f",
            r.data);
  EXPECT_EQ("\xff\xfe\x1f\xff\xfc\x18", r.reply);
}

// A command can be split between reads anywhere.
TEST(TelnetToRawTest, OneByteAtATime) {
  TelnetToRaw t;
  std::string data;
  std::string reply;
  for (const auto c : "a\r\n\xff\xfb\x1f\xff\xfa\x18\x01\xff\xf0\xff\xff"
                      "b"s) {
    const auto r = t.FromCaller(std::string(1, c));
    data += r.data;
    reply += r.reply;
  }
  EXPECT_EQ("a\r\xff"
            "b",
            data);
  EXPECT_EQ("\xff\xfe\x1f", reply);
}

TEST(TelnetToRawTest, ToCaller) {
  EXPECT_EQ("a\0\xff\xff"
            "b"s,
            TelnetToRaw::ToCaller("a\0\xff"
                                  "b"s));
}

#ifndef _WIN32

namespace {

int port_of(SOCKET sock) {
  sockaddr_in a{};
  socklen_t size = sizeof(a);
  EXPECT_EQ(0, getsockname(sock, reinterpret_cast<sockaddr*>(&a), &size));
  return ntohs(a.sin_port);
}

/** Reads exactly size bytes, or as many as come within a few seconds. */
std::string read(SOCKET sock, std::size_t size) {
  std::string s;
  while (s.size() < size) {
    const SOCKET socks[]{sock};
    const auto ready = WaitForInput(socks, 5s);
    if (!ready || ready->empty()) {
      break;
    }
    char ch;
    if (recv(sock, &ch, 1, 0) != 1) {
      break;
    }
    s.push_back(ch);
  }
  return s;
}

void write(SOCKET sock, const std::string& s) {
  EXPECT_TRUE(SendAll(sock, s.data(), static_cast<int>(s.size())));
}

/** A caller (caller.get()) whose call RunProxy has, and a system to connect to. */
class RunProxyTest : public testing::Test {
protected:
  RunProxyTest() {
    int sv[2]{-1, -1};
    EXPECT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM, 0, sv));
    caller.reset(sv[0]);
    wwivd.reset(sv[1]);
  }
  SocketHandle accept_remote() const { return SocketHandle(accept(listener.get(), nullptr, nullptr)); }
  std::string port() const { return std::to_string(port_of(listener.get())); }

  SocketHandle listener{CreateListenSocket(0)};
  SocketHandle caller;
  SocketHandle wwivd;
};

} // namespace

TEST_F(RunProxyTest, Telnet) {
  std::jthread proxy(
      [&] { EXPECT_TRUE(RunProxy("@telnet:127.0.0.1:" + port(), wwivd.get(), false)); });
  auto remote = accept_remote();
  // Everything goes through as it is.
  write(remote.get(), "\0\xff\xfb\x01hi"s);
  EXPECT_EQ("\0\xff\xfb\x01hi"s, read(caller.get(), 6));
  write(caller.get(), "\xff\xfd\x01\r\n");
  EXPECT_EQ("\xff\xfd\x01\r\n", read(remote.get(), 5));
  remote.reset();
}

TEST_F(RunProxyTest, Rlogin) {
  std::jthread proxy(
      [&] { EXPECT_TRUE(RunProxy("@rlogin:guest@127.0.0.1:" + port(), wwivd.get(), false)); });
  auto remote = accept_remote();
  const auto handshake = RloginHandshake("guest");
  EXPECT_EQ(handshake, read(remote.get(), handshake.size()));
  EXPECT_EQ(TelnetToRaw::Start(), read(caller.get(), TelnetToRaw::Start().size()));
  // Only the first zero is the server's answer.
  write(remote.get(), "\0hi\0\xff"s);
  EXPECT_EQ("hi\0\xff\xff"s, read(caller.get(), 5));
  write(caller.get(), "\xff\xfb\x1f"
                      "a\r\n");
  EXPECT_EQ("a\r", read(remote.get(), 2));
  EXPECT_EQ("\xff\xfe\x1f", read(caller.get(), 3));
  caller.reset();
}

TEST_F(RunProxyTest, TellsTheCallerWhenItCantConnect) {
  const auto cmd = "@telnet:127.0.0.1:" + port();
  listener.reset();
  EXPECT_FALSE(RunProxy(cmd, wwivd.get(), false));
  EXPECT_EQ("\r\nUnable to connect.", read(caller.get(), 20));
}

// Text would only break the caller's SSH handshake.
TEST_F(RunProxyTest, RloginOverSsh) {
  EXPECT_FALSE(RunProxy("@rlogin:127.0.0.1:" + port(), wwivd.get(), true));
  wwivd.reset();
  EXPECT_EQ("", read(caller.get(), 1));
}

#endif // _WIN32
