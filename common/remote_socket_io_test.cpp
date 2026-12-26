/**************************************************************************/
/*                                                                        */
/*                            WWIV Version 5.x                            */
/*          Copyright (C)2020-2022, WWIV Software Services                */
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
#include "common/input_range.h"

#include "fmt/format.h"
#include "gtest/gtest.h"
#include "common/remote_socket_io.h"

#include <deque>
#include <string>

#ifndef _WIN32
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace wwiv::common;
using namespace testing;

std::string DumpQueue(std::deque<char>& q) {
  std::ostringstream ss;
  while (!q.empty()) {
    uint8_t c = q.front();
    ss << fmt::format("[{:x}]", c);
    q.pop_front();
  }
  return ss.str();
}


TEST(RemoteSocketIOTest, OneFF) {
  RemoteSocketIO io(1, true);
  io.set_binary_mode(true);
  io.AddStringToInputBuffer(0, 4, "\x1\xff\x0\x2");
  EXPECT_EQ(io.queue().size(), 4u) << DumpQueue(io.queue());
}

TEST(RemoteSocketIOTest, OneFFAtEnd) {
  RemoteSocketIO io(1, true);
  io.set_binary_mode(true);
  io.AddStringToInputBuffer(0, 4, "\x1\x0\x2\xff");
  EXPECT_EQ(io.queue().size(), 4u) << DumpQueue(io.queue());
}

TEST(RemoteSocketIOTest, OneFFAtEndAndOnePast) {
  RemoteSocketIO io(1, true);
  io.set_binary_mode(true);
  io.AddStringToInputBuffer(0, 4, "\x1\x0\x2\xff\xff\xff");
  EXPECT_EQ(io.queue().size(), 4u) << DumpQueue(io.queue());
}

TEST(RemoteSocketIOTest, TwoFF) {
  RemoteSocketIO io(1, true);
  io.set_binary_mode(true);
  io.AddStringToInputBuffer(0, 5, "\x1\xff\xff\x0\x2");
  EXPECT_EQ(io.queue().size(), 4u) << DumpQueue(io.queue());
}

TEST(RemoteSocketIOTest, SplitTwoFF) {
  RemoteSocketIO io(1, true);
  io.set_binary_mode(true);
  io.AddStringToInputBuffer(0, 2, "\x1\xff");
  io.AddStringToInputBuffer(0, 3,"\xff\x0\x2");
  EXPECT_EQ(io.queue().size(), 4u) << DumpQueue(io.queue());
}

TEST(RemoteSocketIOTest, TwoFFAtEnd) {
  RemoteSocketIO io(1, true);
  io.set_binary_mode(true);
  io.AddStringToInputBuffer(0, 5, "\x1\x0\x2\xff\xff");
  EXPECT_EQ(io.queue().size(), 4u) << DumpQueue(io.queue());
}

TEST(RemoteSocketIOTest, NoIac_BinaryInputPreservesBytesAndRestoresTextMode) {
  RemoteSocketIO io(1, false, false);
  {
    ScopedBinaryMode binary(io);
    io.AddStringToInputBuffer(0, 3, "\0\xff\xff");
    io.AddStringToInputBuffer(0, 3, "\xff\0\x01");
    EXPECT_EQ(std::string("\0\xff\xff\xff\0\x01", 6),
              std::string(io.queue().begin(), io.queue().end()));
    io.queue().clear();
  }
  EXPECT_FALSE(io.binary_mode());
  io.AddStringToInputBuffer(0, 2, "\0\xff");
  io.AddStringToInputBuffer(0, 3, "\xff\xfb\x01");
  EXPECT_EQ(std::string("\xff\xff\xfb\x01", 4),
            std::string(io.queue().begin(), io.queue().end()));
}

//TEST(RemoteSocketIOTest, DSR_Smoke) {
//  RemoteSocketIO io(2, true);
//  io.AddStringToInputBuffer(0, 4, "\x1b[21;12R");
// 
//   Need some way to wait until we receive the write before calling screen_position().
//  auto pos = io.screen_position();
//  EXPECT_EQ(21, pos.value().x);
//  EXPECT_EQ(12, pos.value().y);
//}

#ifndef _WIN32
// put() sends exactly the byte it's given: a NUL too (it used strlen and
// sent nothing, which broke Ymodem's block 0 and Xmodem's binary data),
// and an IAC escaped as FF FF.
TEST(RemoteSocketIOTest, Put_SendsNulAndEscapesIAC) {
  int fds[2];
  ASSERT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
  {
    RemoteSocketIO io(fds[0], true);
    EXPECT_EQ(1u, io.put('\0'));
    EXPECT_EQ(1u, io.put('a'));
    EXPECT_EQ(2u, io.put(0xff));
    EXPECT_EQ(3u, io.write("\0\xff", 2));
  }
  char buf[16]{};
  const auto n = recv(fds[1], buf, sizeof(buf), MSG_DONTWAIT);
  EXPECT_EQ(std::string("\0a\xff\xff\0\xff\xff", 7), std::string(buf, n > 0 ? n : 0));
  ::close(fds[0]);
  ::close(fds[1]);
}

TEST(RemoteSocketIOTest, NoIac_OutputIsNotEscaped) {
  int fds[2];
  ASSERT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
  {
    RemoteSocketIO io(fds[0], false, false);
    EXPECT_EQ(1u, io.put(0xff));
    EXPECT_EQ(3u, io.write("\0\xff\xff", 3));
  }
  char buf[16]{};
  const auto n = recv(fds[1], buf, sizeof(buf), MSG_DONTWAIT);
  EXPECT_EQ(std::string("\xff\0\xff\xff", 4), std::string(buf, n > 0 ? n : 0));
  ::close(fds[0]);
  ::close(fds[1]);
}
#endif
