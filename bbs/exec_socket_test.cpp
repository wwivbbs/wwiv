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
#include "gtest/gtest.h"

#include "bbs/exec_socket.h"
#include "bbs/wwivfoss_inband.h"
#include "common/remote_io.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <functional>
#include <algorithm>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono;
using namespace std::string_literals;
using namespace wwiv::bbs;

namespace {

// A caller: hands the pump scripted input (some of it only after a given
// time), captures what it writes, and can hang up at a given time.
class FakeCallerIO final : public wwiv::common::RemoteIO {
public:
  bool open() override { return true; }
  void close(bool) override {}
  unsigned char getW() override { return 0; }
  bool disconnect() override { return true; }
  void purgeIn() override {
    incoming();
    input.clear();
    purged = true;
  }
  unsigned int put(unsigned char ch) override {
    output.push_back(static_cast<char>(ch));
    return 1;
  }
  unsigned int write(const char* buffer, unsigned int count, bool) override {
    if (write_delay.count() > 0) {
      std::this_thread::sleep_for(write_delay);
    }
    output.append(buffer, count);
    return count;
  }
  unsigned int read(char* buffer, unsigned int count) override {
    read_in_binary = read_in_binary || binary_mode();
    const auto n = std::min<size_t>(count, input.size());
    input.copy(buffer, n);
    input.erase(0, n);
    return static_cast<unsigned int>(n);
  }
  bool connected() override { return !hangup_at || steady_clock::now() < *hangup_at; }
  bool incoming() override {
    if (typed_at && steady_clock::now() >= *typed_at) {
      input += typed;
      typed_at.reset();
    }
    while (!typed_later.empty() && steady_clock::now() >= typed_later.front().first) {
      input += typed_later.front().second;
      typed_later.erase(typed_later.begin());
    }
    return !input.empty();
  }
  [[nodiscard]] unsigned int GetHandle() const override { return 0; }

  std::string input;
  std::string output;
  std::optional<steady_clock::time_point> hangup_at;
  // Added to input at typed_at.
  std::string typed;
  std::optional<steady_clock::time_point> typed_at;
  // More input, each added at its time (in order).
  std::vector<std::pair<steady_clock::time_point, std::string>> typed_later;
  bool purged{false};
  // How long each write() takes, to make the pump fall behind the door.
  microseconds write_delay{0};
  // Whether any read() happened in binary mode.
  bool read_in_binary{false};
};

// Reads from sock until want returns true for what was received, or it
// times out. Returns everything received.
std::string read_until(int sock, const std::function<bool(const std::string&)>& want,
                       milliseconds timeout = milliseconds(5000)) {
  std::string got;
  const auto deadline = steady_clock::now() + timeout;
  char buf[256];
  while (!want(got) && steady_clock::now() < deadline) {
    if (const auto n = recv(sock, buf, sizeof(buf), MSG_DONTWAIT); n > 0) {
      got.append(buf, n);
    } else {
      usleep(10000);
    }
  }
  return got;
}

bool contains(const std::string& s, const std::string& what) {
  return s.find(what) != std::string::npos;
}

// Runs door() in a child process connected to the ExecSocket, pumps it
// against io, and returns the pump result. What the door received from the
// BBS is returned in door_received.
struct PumpRun {
  pump_socket_result_t result;
  std::string door_received;
  milliseconds elapsed;
  // The door's exit status from waitpid, or -1 if it had already been
  // reaped (which would lose the door's real exit code).
  int wait_status{-1};
};

PumpRun run_door(ExecSocket& es, FakeCallerIO& io,
                 const std::function<std::string(int sock)>& door) {
  int fds[2];
  EXPECT_EQ(0, pipe(fds));
  const auto port = es.port();
  const auto pid = fork();
  if (pid == 0) {
    ::close(fds[0]);
    const auto sock = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
      _exit(2);
    }
    const auto received = door(sock);
    (void)!write(fds[1], received.data(), received.size());
    ::close(fds[1]);
    _exit(0);
  }
  ::close(fds[1]);
  PumpRun r{};
  const auto sock = es.accept();
  EXPECT_TRUE(sock.has_value());
  if (sock.has_value()) {
    const auto start = steady_clock::now();
    r.result = es.pump_socket(pid, sock.value(), io);
    r.elapsed = duration_cast<milliseconds>(steady_clock::now() - start);
  } else {
    r.result = pump_socket_result_t::socket_error;
  }
  if (r.result != pump_socket_result_t::process_exit) {
    kill(pid, SIGKILL);
  }
  // Read before reaping, so a door returning more than a pipe buffer's
  // worth can't block on the write.
  char buf[1024];
  for (ssize_t n; (n = ::read(fds[0], buf, sizeof(buf))) > 0;) {
    r.door_received.append(buf, n);
  }
  ::close(fds[0]);
  int status = 0;
  if (waitpid(pid, &status, 0) == pid) {
    r.wait_status = status;
  }
  return r;
}

wwivfoss_options_t fast_options() {
  wwivfoss_options_t o{};
  o.heartbeat = seconds(0);
  o.door_hangup_grace = milliseconds(500);
  o.caller_hangup_grace = milliseconds(2000);
  o.socket_closed_grace = milliseconds(1000);
  return o;
}

} // namespace

TEST(ExecSocketWWIVFossTest, DataBothWays) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;
  io.input = "a\xFF" "b"s;

  const auto r = run_door(es, io, [](int sock) {
    const auto got = read_until(sock, [](const auto& s) { return contains(s, "b"); });
    const auto out = "hi\xFF\xFF" "!"s;
    send(sock, out.data(), out.size(), 0);
    usleep(300000);
    return got;
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  // DTR up first, then the caller's data with FF doubled.
  EXPECT_EQ("\xFF\x03" "a\xFF\xFF" "b"s, r.door_received);
  EXPECT_EQ("hi\xFF!"s, io.output);
  // The pump must not reap the door: exec_cmdline needs its exit status.
  ASSERT_NE(-1, r.wait_status);
  EXPECT_TRUE(WIFEXITED(r.wait_status));
  EXPECT_EQ(0, WEXITSTATUS(r.wait_status));
}

TEST(ExecSocketWWIVFossTest, DoorLowersDtr_ReturnsCallerAfterGrace) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;

  const auto r = run_door(es, io, [](int sock) {
    const auto out = "bye\xFF\x01"s;
    send(sock, out.data(), out.size(), 0);
    sleep(30); // Never exits on its own.
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::socket_error, r.result);
  EXPECT_EQ("bye", io.output);
  EXPECT_TRUE(io.connected());
  EXPECT_GE(r.elapsed.count(), 400);
  EXPECT_LT(r.elapsed.count(), 5000);
}

TEST(ExecSocketWWIVFossTest, DoorPulsesDtr_StillHangsUp) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;

  const auto r = run_door(es, io, [](int sock) {
    const auto drop = "bye\xFF\x01"s;
    send(sock, drop.data(), drop.size(), 0);
    usleep(150000);
    const auto raise = "\xFF\x03"s;
    send(sock, raise.data(), raise.size(), 0);
    sleep(30); // Waits for a carrier loss that never comes.
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::socket_error, r.result);
  EXPECT_GE(r.elapsed.count(), 400);
  EXPECT_LT(r.elapsed.count(), 5000);
}

TEST(ExecSocketWWIVFossTest, DoorLowersDtr_ExitsWithinGrace) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;

  const auto r = run_door(es, io, [](int sock) {
    const auto out = "bye\xFF\x01"s;
    send(sock, out.data(), out.size(), 0);
    usleep(100000);
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
}

TEST(ExecSocketWWIVFossTest, DoorLowersDtr_CallerKeysDiscarded) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;
  io.typed = "xyz";
  io.typed_at = steady_clock::now() + milliseconds(200);

  const auto r = run_door(es, io, [](int sock) {
    const auto out = "bye\xFF\x01"s;
    send(sock, out.data(), out.size(), 0);
    // Stay up within the grace period, collecting anything sent to us.
    return read_until(sock, [](const auto&) { return false; }, milliseconds(400));
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  // Neither sent to the door nor left queued to run as BBS commands.
  EXPECT_EQ("\xFF\x03"s, r.door_received);
  EXPECT_TRUE(io.input.empty());
}

TEST(ExecSocketWWIVFossTest, DoorLowersDtr_IgnoredBeforeDoorSpeaks) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;
  io.typed = "k";
  io.typed_at = steady_clock::now() + milliseconds(200);

  // A stale FF 01 before the door has said anything: not a hangup.
  const auto r = run_door(es, io, [](int sock) {
    const auto out = "\xFF\x01"s;
    send(sock, out.data(), out.size(), 0);
    return read_until(sock, [](const auto& s) { return contains(s, "k"); }, milliseconds(2000));
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ("\xFF\x03k"s, r.door_received);
}

TEST(ExecSocketWWIVFossTest, DoorLowersDtr_StaleDropCoalescedWithBanner) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;
  io.typed = "k";
  io.typed_at = steady_clock::now() + milliseconds(800);

  // A stale drop, the raise and the banner in one write, so they arrive in
  // one recv. The door must outlive door_hangup_grace and get the key.
  const auto r = run_door(es, io, [](int sock) {
    const auto out = "\xFF\x01\xFF\x03Welcome!"s;
    send(sock, out.data(), out.size(), 0);
    return read_until(sock, [](const auto& s) { return contains(s, "k"); }, milliseconds(3000));
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ("\xFF\x03k"s, r.door_received);
  EXPECT_EQ("Welcome!", io.output);
}

TEST(ExecSocketWWIVFossTest, DoorLowersDtr_NoHeartbeatDuringGrace) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  auto opts = fast_options();
  opts.heartbeat = seconds(1);
  opts.door_hangup_grace = milliseconds(3000);
  es.enable_wwivfoss(opts);
  FakeCallerIO io;

  // Hangs up, then stays around (without exiting) long enough for several
  // heartbeats, recording everything it gets after the drop.
  const auto r = run_door(es, io, [](int sock) {
    const auto out = "bye\xFF\x01"s;
    send(sock, out.data(), out.size(), 0);
    // Drain whatever was already sent before the drop was seen.
    usleep(150000);
    char buf[256];
    while (recv(sock, buf, sizeof(buf), MSG_DONTWAIT) > 0) {
    }
    return read_until(sock, [](const auto&) { return false; }, milliseconds(1800));
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ("", r.door_received);
}

TEST(ExecSocketWWIVFossTest, DoorClosesSocket_GetsLongerGrace) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;

  // Closes the socket, then keeps working (e.g. writing score files) for
  // longer than door_hangup_grace but within socket_closed_grace.
  const auto r = run_door(es, io, [](int sock) {
    ::close(sock);
    usleep(700000);
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
}

TEST(ExecSocketWWIVFossTest, DoorSocketReset) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;

  // Resets the connection (RST, not FIN) and never exits. On Linux a later
  // recv returns 0 anyway; on Windows recv keeps failing with WSAECONNRESET,
  // which only the read error check catches.
  const auto r = run_door(es, io, [](int sock) {
    usleep(200000);
    linger lg{1, 0};
    setsockopt(sock, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
    ::close(sock);
    sleep(30);
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::socket_error, r.result);
  // Noticed right away and waited socket_closed_grace, not a heartbeat.
  EXPECT_GE(r.elapsed.count(), 900);
  EXPECT_LT(r.elapsed.count(), 4000);
}

TEST(ExecSocketWWIVFossTest, CallerHangup_SendsDtrLow) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;
  io.hangup_at = steady_clock::now() + milliseconds(300);

  const auto r = run_door(es, io, [](int sock) {
    // Exit as soon as the BBS reports the caller is gone.
    return read_until(sock, [](const auto& s) { return contains(s, "\xFF\x01"s); });
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ("\xFF\x03\xFF\x01"s, r.door_received);
}

TEST(ExecSocketWWIVFossTest, Heartbeat) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  auto opts = fast_options();
  opts.heartbeat = seconds(1);
  es.enable_wwivfoss(opts);
  FakeCallerIO io;

  const auto r = run_door(es, io, [](int sock) {
    return read_until(sock, [](const auto&) { return false; }, milliseconds(2500));
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  // The initial FF 03 plus two heartbeats.
  EXPECT_EQ("\xFF\x03\xFF\x03\xFF\x03"s, r.door_received);
}

TEST(ExecSocketWWIVFossTest, BulkBothWays_DoorNotReading) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;
  static constexpr size_t size = 1024 * 1024;
  io.input = std::string(size, 'c');

  // Writes everything before reading anything, so if the pump blocks
  // sending to the door, both sides wait on each other.
  const auto r = run_door(es, io, [](int sock) {
    const std::string out(size, 'd');
    for (size_t sent = 0; sent < out.size();) {
      const auto n = send(sock, out.data() + sent, out.size() - sent, 0);
      if (n <= 0) {
        return std::string("send failed");
      }
      sent += static_cast<size_t>(n);
    }
    const auto got = read_until(sock, [](const auto& s) { return s.size() >= size + 2; },
                                milliseconds(10000));
    return std::to_string(got.size());
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ(std::to_string(size + 2), r.door_received);
  EXPECT_EQ(size, io.output.size());
  EXPECT_LT(r.elapsed.count(), 10000);
}

// Without WWIVFOSS (Listen Socket Port, Unix socket): #1735.

// Reads until the BBS closes the connection.
static std::string read_to_eof(int sock) {
  char buf[256];
  while (recv(sock, buf, sizeof(buf), 0) > 0) {
  }
  return "eof";
}

TEST(ExecSocketTest, CallerHangup_DoorSeesSocketCloseAndExits) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.set_exit_grace(milliseconds(3000));
  FakeCallerIO io;
  io.hangup_at = steady_clock::now() + milliseconds(300);

  const auto r = run_door(es, io, [](int sock) { return read_to_eof(sock); });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ("eof", r.door_received);
  // Exited on its own, well within the grace period.
  EXPECT_LT(r.elapsed.count(), 2000);
}

TEST(ExecSocketTest, CallerHangup_DoorIgnoresIt_GivesUpAfterGrace) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.set_exit_grace(milliseconds(1000));
  FakeCallerIO io;
  io.hangup_at = steady_clock::now() + milliseconds(100);

  const auto r = run_door(es, io, [](int) {
    usleep(5000000);
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::socket_error, r.result);
  EXPECT_GE(r.elapsed.count(), 900);
  EXPECT_LT(r.elapsed.count(), 4000);
}

TEST(ExecSocketTest, DoorClosesSocket_GetsGrace) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.set_exit_grace(milliseconds(3000));
  FakeCallerIO io;

  // Closes the socket, then keeps working (e.g. writing score files).
  const auto r = run_door(es, io, [](int sock) {
    ::close(sock);
    usleep(700000);
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
}

// Keys the caller types while the door finishes up aren't left queued to
// run as BBS commands.
TEST(ExecSocketTest, DoorClosesSocket_CallerKeysDropped) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.set_exit_grace(milliseconds(3000));
  FakeCallerIO io;
  io.typed = "xyz";
  io.typed_at = steady_clock::now() + milliseconds(300);

  const auto r = run_door(es, io, [](int sock) {
    usleep(100000);
    ::close(sock);
    usleep(600000);
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_TRUE(io.purged);
  EXPECT_TRUE(io.input.empty());
}

// A door that resets its connection (RST, not FIN) is treated like one that
// closed it and gets its grace period. On Linux a later recv returns 0
// anyway; on Windows recv keeps failing with WSAECONNRESET, which only the
// read error check catches.
TEST(ExecSocketTest, DoorSocketReset_GetsGrace) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.set_exit_grace(milliseconds(3000));
  FakeCallerIO io;

  const auto r = run_door(es, io, [](int sock) {
    usleep(200000);
    linger lg{1, 0};
    setsockopt(sock, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
    ::close(sock);
    usleep(500000);
    return std::string();
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_LT(r.elapsed.count(), 2500);
}


// #1736: a door's output reaches the caller as soon as it's sent, and a key
// the caller types reaches the door without waiting out a fixed poll.
TEST(ExecSocketTest, Echo_LowLatency) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  FakeCallerIO io;
  io.typed = "k";
  io.typed_at = steady_clock::now() + milliseconds(200);

  // Echoes the key back, and reports how long it took to arrive after the
  // door's greeting went out.
  const auto r = run_door(es, io, [](int sock) {
    usleep(100000);
    (void)!send(sock, "hi", 2, 0);
    const auto got = read_until(sock, [](const auto& s) { return !s.empty(); });
    (void)!send(sock, got.data(), got.size(), 0);
    usleep(100000);
    return got;
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ("k", r.door_received);
  EXPECT_EQ("hik", io.output);
}

// #1736: bulk transfers aren't capped at 1 KB per 100 ms each way.
TEST(ExecSocketTest, BulkBothWays_DoorNotReading) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  FakeCallerIO io;
  static constexpr size_t size = 4 * 1024 * 1024;
  io.input = std::string(size, 'c');

  // Writes everything before reading anything, so if the pump blocks
  // sending to the door, both sides wait on each other.
  const auto r = run_door(es, io, [](int sock) {
    const std::string out(size, 'd');
    for (size_t sent = 0; sent < out.size();) {
      const auto n = send(sock, out.data() + sent, out.size() - sent, 0);
      if (n <= 0) {
        return std::string("send failed");
      }
      sent += static_cast<size_t>(n);
    }
    const auto got =
        read_until(sock, [](const auto& s) { return s.size() >= size; }, milliseconds(10000));
    return std::to_string(got.size());
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ(std::to_string(size), r.door_received);
  EXPECT_EQ(size, io.output.size());
  // The old pump would have taken over 400 seconds each way.
  EXPECT_LT(r.elapsed.count(), 5000);
}

// #1736: keys typed while the door is idle reach it within a few
// milliseconds, not after the old pump's fixed 100 ms sleep.
TEST(ExecSocketTest, Keystrokes_ReachDoorQuickly) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  FakeCallerIO io;
  static constexpr int keys = 16;
  // Staggered so they land at different points in any fixed poll cycle.
  const auto first = steady_clock::now() + milliseconds(300);
  std::vector<steady_clock::time_point> typed_at;
  for (int i = 0; i < keys; i++) {
    typed_at.push_back(first + milliseconds(i * 137));
    io.typed_later.emplace_back(typed_at.back(), std::string(1, static_cast<char>('a' + i)));
  }

  // Returns how long each key took to arrive. steady_clock is system wide,
  // so the times are comparable across the fork.
  const auto r = run_door(es, io, [&](int sock) {
    std::string result;
    std::string got;
    while (got.size() < static_cast<size_t>(keys)) {
      pollfd p{sock, POLLIN, 0};
      if (poll(&p, 1, 5000) <= 0) {
        break;
      }
      char buf[64];
      const auto n = recv(sock, buf, sizeof(buf), 0);
      if (n <= 0) {
        break;
      }
      const auto now = steady_clock::now();
      for (ssize_t j = 0; j < n && got.size() < typed_at.size(); j++) {
        const auto delay = duration_cast<milliseconds>(now - typed_at[got.size()]).count();
        result += std::to_string(delay) + " ";
        got.push_back(buf[j]);
      }
    }
    return got + ":" + result;
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  ASSERT_TRUE(r.door_received.starts_with("abcdefghijklmnop:")) << r.door_received;
  std::vector<long long> delays;
  std::istringstream in(r.door_received.substr(keys + 1));
  for (long long d; in >> d;) {
    delays.push_back(d);
  }
  ASSERT_EQ(static_cast<size_t>(keys), delays.size()) << r.door_received;
  std::ranges::sort(delays);
  // The median, so one key held up by a busy machine doesn't fail it. The
  // old pump's fixed 100 ms sleep put the median near 50 ms; now it's the
  // 10 ms idle wait at most.
  EXPECT_LT(delays[keys / 2], 35) << r.door_received;
}

// A door that sends the last of its output and exits at once (a Zmodem
// sender's final frames): everything it sent still reaches the caller,
// even when the pump notices the exit before it has read it all.
static std::string send_then_exit(int sock, size_t size) {
  const std::string out(size, 'e');
  for (size_t sent = 0; sent < out.size();) {
    const auto n = send(sock, out.data() + sent, out.size() - sent, 0);
    if (n <= 0) {
      return "send failed";
    }
    sent += static_cast<size_t>(n);
  }
  // Read what the BBS sent (WWIVFOSS's line state), as a real door would:
  // closing a socket with unread input sends RST, and the kernel then drops
  // what the BBS hasn't read yet, which no pump can recover.
  char buf[256];
  while (recv(sock, buf, sizeof(buf), MSG_DONTWAIT) > 0) {
  }
  return "sent";
}

TEST(ExecSocketTest, DoorExits_OutputStillDelivered) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  FakeCallerIO io;
  // 16 KB per write at 2 ms each: 2 MB takes the pump ~250 ms to pass on,
  // long after the door has finished sending and exited.
  io.write_delay = milliseconds(2);
  static constexpr size_t size = 2 * 1024 * 1024;

  const auto r = run_door(es, io, [](int sock) { return send_then_exit(sock, size); });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ("sent", r.door_received);
  EXPECT_EQ(size, io.output.size());
}

TEST(ExecSocketWWIVFossTest, DoorExits_OutputStillDelivered) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  es.enable_wwivfoss(fast_options());
  FakeCallerIO io;
  io.write_delay = milliseconds(2);
  static constexpr size_t size = 2 * 1024 * 1024;

  // Like WWIVFOSS, wait for the BBS's opening line state (FF 03) first.
  const auto r = run_door(es, io, [](int sock) {
    read_until(sock, [](const auto& s) { return s.size() >= 2; });
    return send_then_exit(sock, size);
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ(size, io.output.size());
}

// EFLAG_BINARY (a chain's Binary option, or a protocol): the caller's input
// is read in binary mode while the door runs, and the mode is put back.
TEST(ExecSocketTest, Binary_SetWhilePumping) {
  for (const auto binary : {false, true}) {
    ExecSocket es(0);
    ASSERT_TRUE(es.listening());
    es.set_binary(binary);
    FakeCallerIO io;
    io.typed = "k";
    io.typed_at = steady_clock::now() + milliseconds(100);

    const auto r = run_door(es, io, [](int sock) {
      return read_until(sock, [](const auto& s) { return !s.empty(); });
    });

    EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
    EXPECT_EQ("k", r.door_received);
    EXPECT_EQ(binary, io.read_in_binary);
    EXPECT_FALSE(io.binary_mode());
  }
}

// The door is always a local child process, so the listener must only be
// reachable over loopback (#1874).
TEST(ExecSocketTest, Port_ListensOnLoopbackOnly) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  EXPECT_NE(0, es.port());
  EXPECT_EQ("127.0.0.1", es.listen_address());
}

TEST(ExecSocketTest, Port_AcceptsLoopbackDoor) {
  ExecSocket es(0);
  ASSERT_TRUE(es.listening());
  FakeCallerIO io;
  io.typed = "x";
  io.typed_at = steady_clock::now();

  const auto r = run_door(es, io, [](int sock) {
    return read_until(sock, [](const auto& s) { return !s.empty(); });
  });

  EXPECT_EQ(pump_socket_result_t::process_exit, r.result);
  EXPECT_EQ("x", r.door_received);
}

namespace {

sockaddr_storage v4(const char* ip, socklen_t& len) {
  sockaddr_storage ss{};
  auto* in = reinterpret_cast<sockaddr_in*>(&ss);
  in->sin_family = AF_INET;
  EXPECT_EQ(1, inet_pton(AF_INET, ip, &in->sin_addr));
  len = sizeof(sockaddr_in);
  return ss;
}

sockaddr_storage v6(const char* ip, socklen_t& len) {
  sockaddr_storage ss{};
  auto* in6 = reinterpret_cast<sockaddr_in6*>(&ss);
  in6->sin6_family = AF_INET6;
  EXPECT_EQ(1, inet_pton(AF_INET6, ip, &in6->sin6_addr));
  len = sizeof(sockaddr_in6);
  return ss;
}

bool loopback_v4(const char* ip) {
  socklen_t len{};
  const auto ss = v4(ip, len);
  return ExecSocket::is_loopback_address(reinterpret_cast<const sockaddr*>(&ss), len);
}

bool loopback_v6(const char* ip) {
  socklen_t len{};
  const auto ss = v6(ip, len);
  return ExecSocket::is_loopback_address(reinterpret_cast<const sockaddr*>(&ss), len);
}

} // namespace

// What ExecSocket::accept() uses to reject a door connection that isn't from
// this machine (a non-loopback peer can't reach the loopback listener on CI,
// so the check itself is tested here).
TEST(ExecSocketTest, IsLoopbackAddress) {
  EXPECT_TRUE(loopback_v4("127.0.0.1"));
  EXPECT_TRUE(loopback_v4("127.1.2.3"));
  EXPECT_TRUE(loopback_v4("127.255.255.255"));
  EXPECT_FALSE(loopback_v4("0.0.0.0"));
  EXPECT_FALSE(loopback_v4("10.0.0.1"));
  EXPECT_FALSE(loopback_v4("192.168.1.10"));
  EXPECT_FALSE(loopback_v4("128.0.0.1"));
  EXPECT_FALSE(loopback_v4("1.127.0.1"));

  EXPECT_TRUE(loopback_v6("::1"));
  EXPECT_TRUE(loopback_v6("::ffff:127.0.0.1"));
  EXPECT_TRUE(loopback_v6("::ffff:127.9.8.7"));
  EXPECT_FALSE(loopback_v6("::"));
  EXPECT_FALSE(loopback_v6("::2"));
  EXPECT_FALSE(loopback_v6("::ffff:10.0.0.1"));
  EXPECT_FALSE(loopback_v6("::127.0.0.1"));
  EXPECT_FALSE(loopback_v6("fe80::1"));
  EXPECT_FALSE(loopback_v6("2001:db8::1"));
}

TEST(ExecSocketTest, IsLoopbackAddress_BadInput) {
  EXPECT_FALSE(ExecSocket::is_loopback_address(nullptr, 0));

  socklen_t len{};
  auto ss = v4("127.0.0.1", len);
  const auto* sa = reinterpret_cast<const sockaddr*>(&ss);
  EXPECT_FALSE(ExecSocket::is_loopback_address(sa, len - 1));
  EXPECT_FALSE(ExecSocket::is_loopback_address(sa, 0));

  ss.ss_family = AF_UNIX;
  EXPECT_FALSE(ExecSocket::is_loopback_address(sa, sizeof(ss)));

  auto ss6 = v6("::1", len);
  EXPECT_FALSE(
      ExecSocket::is_loopback_address(reinterpret_cast<const sockaddr*>(&ss6), len - 1));
}
