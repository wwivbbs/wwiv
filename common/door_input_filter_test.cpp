/**************************************************************************/
/*                                                                        */
/*                                WWIV Version 5                          */
/*             Copyright (C)1998-2022, WWIV Software Services             */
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
#include "common/door_input_filter.h"
#include "common/null_remote_io.h"
#include "common/remote_socket_io.h"
#include "gtest/gtest.h"

#include <vector>

using namespace wwiv::common;

namespace {

using Bytes = std::vector<uint8_t>;

Bytes FilterBytes(DoorInputFilter& filter, const Bytes& input) {
  Bytes out;
  for (const auto ch : input) {
    if (const auto filtered = filter.Filter(ch)) {
      out.push_back(*filtered);
    }
  }
  return out;
}

Bytes Telnet(const Bytes& input) {
  DoorInputFilter filter(true);
  return FilterBytes(filter, input);
}

Bytes Other(const Bytes& input) {
  DoorInputFilter filter(false);
  return FilterBytes(filter, input);
}

} // namespace

TEST(DoorInputFilterTest, CarriageReturnSequences) {
  // SyncTERM 2.0 sends CR NUL over telnet, and other telnet clients may send
  // CR LF. These, and a bare CR, all reach the door as CR.
  EXPECT_EQ((Bytes{'1', '\r'}), Telnet({'1', '\r', 0}));
  EXPECT_EQ((Bytes{'1', '\r'}), Telnet({'1', '\r', '\n'}));
  EXPECT_EQ(Bytes{'\r'}, Telnet({'\r'}));
  EXPECT_EQ((Bytes{'\r', 'a'}), Telnet({'\r', 'a'}));
  EXPECT_EQ((Bytes{'\r', '\r', '\r'}), Telnet({'\r', '\r', 0, '\r', '\n'}));
}

TEST(DoorInputFilterTest, UnrelatedNulAndLineFeedAreKept) {
  EXPECT_EQ(Bytes({0, '\n', '\r', 0, '\n'}), Telnet({0, '\n', '\r', 0, 0, '\n'}));
}

TEST(DoorInputFilterTest, DoubledIacIsLiteral) {
  EXPECT_EQ(Bytes({255}), Telnet({255, 255}));
  EXPECT_EQ(Bytes({255, 255, 'a'}), Telnet({255, 255, 255, 255, 'a'}));
  EXPECT_EQ(Bytes({'\r', 255, '\n'}), Telnet({'\r', 255, 255, '\n'}));
}

TEST(DoorInputFilterTest, SkipsNegotiationCommands) {
  for (const uint8_t cmd : {251, 252, 253, 254}) {
    EXPECT_EQ(Bytes({'a', 'b'}), Telnet({'a', 255, cmd, 3, 'b'})) << static_cast<int>(cmd);
  }
}

TEST(DoorInputFilterTest, SkipsTwoByteCommands) {
  // SE, NOP, Data Mark, Break, Interrupt Process, Abort Output, Are You There,
  // Erase Character, Erase Line, and Go Ahead.
  for (const uint8_t cmd : {240, 241, 242, 243, 244, 245, 246, 247, 248, 249}) {
    EXPECT_EQ(Bytes({'a', 'b', 'c'}), Telnet({'a', 255, cmd, 'b', 'c'})) << static_cast<int>(cmd);
  }
}

TEST(DoorInputFilterTest, SkipsSubnegotiation) {
  // NAWS: 80 x 25.
  EXPECT_EQ(Bytes({'a', 'b'}), Telnet({'a', 255, 250, 31, 0, 80, 0, 25, 255, 240, 'b'}));
  // An escaped 0xFF followed by 240 doesn't end the subnegotiation.
  EXPECT_EQ(Bytes({'a', 'b'}),
            Telnet({'a', 255, 250, 24, 0, 255, 255, 240, '\r', 3, 255, 240, 'b'}));
}

TEST(DoorInputFilterTest, RecoversFromInterruptedSubnegotiation) {
  EXPECT_EQ(Bytes({'b'}), Telnet({255, 250, 24, 255, 253, 3, 'b'}));
}

TEST(DoorInputFilterTest, UnterminatedSubnegotiationGivesUp) {
  Bytes closed = {255, 250};
  closed.insert(closed.end(), 1022, 'x');
  closed.insert(closed.end(), {255, 240, 'b'});
  EXPECT_EQ(Bytes({'b'}), Telnet(closed));

  Bytes open = {255, 250};
  open.insert(open.end(), 1024, 'x');
  open.push_back('b');
  EXPECT_EQ(Bytes({'b'}), Telnet(open));

  // A later subnegotiation gets the full allowance again.
  Bytes twice = open;
  twice.insert(twice.end(), {255, 250});
  twice.insert(twice.end(), 1022, 'x');
  twice.insert(twice.end(), {255, 240, 'c'});
  EXPECT_EQ(Bytes({'b', 'c'}), Telnet(twice));
}

TEST(DoorInputFilterTest, UnterminatedSubnegotiationEndsOnCommand) {
  // The byte past the limit is an IAC, so it starts a command, not data.
  Bytes input = {255, 250};
  input.insert(input.end(), 1024, 'x');
  input.insert(input.end(), {255, 253, 3, 'b'});
  EXPECT_EQ(Bytes({'b'}), Telnet(input));
}

TEST(DoorInputFilterTest, CommandsBetweenCarriageReturnAndTrailer) {
  EXPECT_EQ(Bytes({'\r', 'a'}), Telnet({'\r', 255, 241, 0, 'a'}));
}

TEST(DoorInputFilterTest, SkipsControlC) {
  EXPECT_EQ(Bytes({'a', 'b'}), Telnet({'a', 3, 'b'}));
  EXPECT_EQ(Bytes({'a', 'b'}), Other({'a', 3, 'b'}));
}

TEST(DoorInputFilterTest, NonTelnetPassesHighBytes) {
  const Bytes input = {255, 253, 4, 255, 255, 255, 250, 'x', 255, 240};
  EXPECT_EQ(input, Other(input));
  EXPECT_EQ(Bytes({'\r', 0, '\r', '\n', '\r'}), Other({'\r', 0, '\r', '\n', '\r'}));
}

TEST(DoorInputFilterTest, SshEnterFollowedByDoorwayUpIsKept) {
  RemoteSocketIO ssh(0, false);
  DoorInputFilter filter(ssh.is_telnet());
  // Enter, then doorway-mode Up (NUL followed by scan code 0x48).
  EXPECT_EQ(Bytes({'\r'}), FilterBytes(filter, {'\r'}));
  EXPECT_EQ(Bytes({0, 0x48}), FilterBytes(filter, {0, 0x48}));
  // The next key, Ctrl-J, also reaches the door after a later Enter.
  EXPECT_EQ(Bytes({'\r', '\r'}), FilterBytes(filter, {'\r', '\r'}));
  EXPECT_EQ(Bytes({'\n'}), FilterBytes(filter, {'\n'}));
  // Ctrl-C is still dropped for SSH.
  EXPECT_EQ(Bytes({'\r', 'a'}), FilterBytes(filter, {'\r', 3, 'a'}));
}

TEST(DoorInputFilterTest, KeepsStateBetweenCalls) {
  DoorInputFilter filter(true);
  Bytes out;
  const std::vector<Bytes> reads = {{'1', '\r'},       {0, '2', '\r'}, {'\n', 255},  {253},
                                    {3, 255, 250, 31}, {0, 80},        {0, 25, 255}, {240, 255},
                                    {255, '\r'},       {'a'}};
  for (const auto& chunk : reads) {
    const auto filtered = FilterBytes(filter, chunk);
    out.insert(out.end(), filtered.begin(), filtered.end());
  }
  EXPECT_EQ(Bytes({'1', '\r', '2', '\r', 255, '\r', 'a'}), out);
}

TEST(DoorInputFilterTest, ConnectionTypeOfRemoteIO) {
  RemoteSocketIO telnet(0, true);
  RemoteSocketIO ssh(0, false);
  NullRemoteIO local(nullptr);
  EXPECT_TRUE(telnet.is_telnet());
  EXPECT_FALSE(ssh.is_telnet());
  EXPECT_FALSE(local.is_telnet());
}
