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
#include "core/file.h"
#include "core/net.h"
#include "core/scope_exit.h"
#include "core/socket_connection.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "core/textfile.h"
#include "fmt/format.h"
#include "sdk/config.h"
#include "sdk/wwivd_config.h"
#include "wwivd/node_manager.h"
#include "wwivd/node_process.h"
#include "wwivd/wwivd.h"
#include "wwivd/wwivd_non_http.h"

#include "gtest/gtest.h"
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <grp.h>
#include <pwd.h>
#include <string>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;
using namespace wwiv::wwivd;

#ifdef __linux__

namespace {
bool fd_is_open(int fd) { return fcntl(fd, F_GETFD) != -1 || errno != EBADF; }
} // namespace

// The child must inherit only the caller's socket, not other callers'
// sockets (which are close-on-exec, as wwivd's accepted sockets are), and
// wwivd's copy of the caller's socket must be closed once the child runs.
TEST(ExecCommandAndWaitTest, ChildInheritsOnlyItsOwnSocket) {
  test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  NodeManager nodes(config, ConnectionType::TELNET);

  int mine[2]{-1, -1};
  int other[2]{-1, -1};
  ASSERT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, mine));
  ASSERT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, other));

  const auto out = helper.TempDir() / "fds.txt";
  // $$ is the shell's pid; record which of the two fds it has open.
  const auto cmd = fmt::format(
      "for f in {} {}; do if [ -e /proc/$$/fd/$f ]; then echo $f; fi; done > '{}'", mine[0],
      other[0], out.string());

  const wwivd_config_t wc{};
  EXPECT_TRUE(ExecCommandAndWait(wc, nodes, cmd, "[test] ", 1, SocketHandle(mine[0])));

  // Check before opening anything else, which could reuse the fd number.
  // Our copy of the caller's socket is gone; other callers' are untouched.
  EXPECT_FALSE(fd_is_open(mine[0]));
  EXPECT_TRUE(fd_is_open(other[0]));

  TextFile tf(out, "rt");
  ASSERT_TRUE(tf.IsOpen());
  EXPECT_EQ(StrCat(mine[0], "\n"), tf.ReadFileIntoString());

  close(mine[1]);
  close(other[0]);
  close(other[1]);
}

// The child starts in working_dir, and wwivd's own directory is left alone
// (other threads are launching children from it at the same time).
TEST(ExecCommandAndWaitTest, ChildStartsInWorkingDir) {
  test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  NodeManager nodes(config, ConnectionType::TELNET);
  // The quote checks the directory is passed to the shell safely.
  ASSERT_TRUE(helper.Mkdir("it's here"));
  const auto dir = helper.Dir("it's here");
  const auto out = helper.TempDir() / "pwd.txt";
  const auto before = File::current_directory();

  const wwivd_config_t wc{};
  EXPECT_TRUE(ExecCommandAndWait(wc, nodes, fmt::format("pwd -P > '{}'", out.string()), "[test] ",
                                 1, SocketHandle{}, dir));
  EXPECT_EQ(before, File::current_directory());

  TextFile tf(out, "rt");
  ASSERT_TRUE(tf.IsOpen());
  EXPECT_EQ(StrCat(std::filesystem::canonical(dir).string(), "\n"), tf.ReadFileIntoString());
}

TEST(ExecCommandAndWaitTest, MissingWorkingDirFails) {
  test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  NodeManager nodes(config, ConnectionType::TELNET);

  const wwivd_config_t wc{};
  EXPECT_FALSE(ExecCommandAndWait(wc, nodes, "true", "[test] ", 1, SocketHandle{},
                                  helper.TempDir() / "missing"));
}

TEST(SwitchToNonRootUserTest, NotRoot_IsANoOp) {
  if (geteuid() == 0) {
    GTEST_SKIP() << "Running as root";
  }
  const auto uid = getuid();
  EXPECT_TRUE(SwitchToNonRootUser("no-such-wwiv-user"));
  EXPECT_EQ(uid, getuid());
}

// These change users for good, so they run in a child process. They only
// run as root (e.g. sudo _build/linux-debug/wwivd/wwivd_tests).
static int RunInChild(const std::function<int()>& fn) {
  const auto pid = fork();
  if (pid == -1) {
    ADD_FAILURE() << "fork failed: " << std::strerror(errno);
    return -1;
  }
  if (pid == 0) {
    _exit(fn());
  }
  int status = 0;
  if (waitpid(pid, &status, 0) != pid) {
    ADD_FAILURE() << "waitpid failed: " << std::strerror(errno);
    return -1;
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

TEST(SwitchToNonRootUserTest, Root_UnknownUserFails) {
  if (geteuid() != 0) {
    GTEST_SKIP() << "Needs root";
  }
  const auto child = [] {
    if (SwitchToNonRootUser("no-such-wwiv-user")) {
      return 1;
    }
    return geteuid() == 0 ? 0 : 2;
  };
  EXPECT_EQ(0, RunInChild(child));
}

TEST(SwitchToNonRootUserTest, Root_SwitchesForGood) {
  if (geteuid() != 0) {
    GTEST_SKIP() << "Needs root";
  }
  const auto* pw = getpwnam("nobody");
  if (pw == nullptr) {
    GTEST_SKIP() << "No 'nobody' user";
  }
  const auto uid = pw->pw_uid;
  const auto gid = pw->pw_gid;
  const auto child = [=] {
    if (!SwitchToNonRootUser("nobody")) {
      return 1;
    }
    if (getuid() != uid || geteuid() != uid || getgid() != gid || getegid() != gid) {
      return 2;
    }
    // Root's groups are gone.
    gid_t groups[256];
    const auto n = getgroups(256, groups);
    for (int i = 0; i < n; i++) {
      if (groups[i] == 0) {
        return 3;
      }
    }
    return setuid(0) == 0 ? 4 : 0;
  };
  EXPECT_EQ(0, RunInChild(child));
}

// A child never gets wwivd's terminal as stdin (when wwivd runs in one,
// bbs -e would be stopped as a background job trying to use it).
TEST(ExecCommandAndWaitTest, StdinIsDevNull) {
  test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  NodeManager nodes(config, ConnectionType::TELNET);
  const auto out = helper.TempDir() / "stdin.txt";

  const wwivd_config_t wc{};
  EXPECT_TRUE(ExecCommandAndWait(wc, nodes,
                                 fmt::format("readlink /proc/$$/fd/0 > '{}'", out.string()),
                                 "[test] ", 1, SocketHandle{}));
  TextFile tf(out, "rt");
  ASSERT_TRUE(tf.IsOpen());
  EXPECT_EQ("/dev/null\n", tf.ReadFileIntoString());
}

namespace {

// A connected pair: wwivd's end in a SocketConnection, and the caller's.
struct caller_t {
  caller_t() {
    int sv[2]{-1, -1};
    EXPECT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM, 0, sv));
    ours = SocketHandle(sv[0]);
    theirs = SocketHandle(sv[1]);
    conn = std::make_unique<SocketConnection>(ours.get(),
                                              SocketConnection::ExitMode::LEAVE_SOCKET_OPEN);
  }
  void type(const std::string& keys) const {
    ASSERT_EQ(static_cast<ssize_t>(keys.size()), write(theirs.get(), keys.data(), keys.size()));
  }
  // Everything wwivd sent so far.
  [[nodiscard]] std::string screen() const {
    std::string out;
    char buf[4096];
    for (;;) {
      const auto n = recv(theirs.get(), buf, sizeof buf, MSG_DONTWAIT);
      if (n <= 0) {
        return out;
      }
      out.append(buf, static_cast<std::size_t>(n));
    }
  }
  SocketHandle ours;
  SocketHandle theirs;
  std::unique_ptr<SocketConnection> conn;
};

} // namespace

TEST(RunMailerPromptTest, EscTwiceLetsTheCallerIn) {
  caller_t caller;
  caller.type("\x1b\x1b");
  wwivd_blocking_t b{};
  const auto start = std::chrono::steady_clock::now();
  EXPECT_TRUE(RunMailerPrompt(*caller.conn, b, false, mailer_screens_t{}));
  EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(2));
  EXPECT_NE(std::string::npos, caller.screen().find("Press <ESC> twice"));
}

TEST(RunMailerPromptTest, TimesOutWithANumberAndTheExpiredScreen) {
  caller_t caller;
  wwivd_blocking_t b{};
  b.mailer_seconds = 1;
  b.mailer_countdown = wwivd_mailer_countdown_t::number;
  b.mailer_countdown_x = 5;
  b.mailer_countdown_y = 3;
  mailer_screens_t screens;
  screens.prompt = "HELLO";
  screens.expired = "BYE";
  EXPECT_FALSE(RunMailerPrompt(*caller.conn, b, true, screens));
  const auto s = caller.screen();
  const std::string save{'\x1b', '7'};
  const std::string restore{'\x1b', '8'};
  EXPECT_EQ(0u, s.find(StrCat("HELLO\x1b[?25l", save, "\x1b[3;5H1", restore, "\x1b[?25h"))) << s;
  EXPECT_TRUE(s.ends_with("BYE")) << s;
  EXPECT_EQ(std::string::npos, s.find("Press <ESC>"));
}

TEST(RunMailerPromptTest, FramesReplaceTheCountdown) {
  caller_t caller;
  wwivd_blocking_t b{};
  b.mailer_seconds = 2;
  mailer_screens_t screens;
  screens.prompt = "P";
  screens.frames = {{2, "[two]"}, {1, "[one]"}};
  EXPECT_FALSE(RunMailerPrompt(*caller.conn, b, true, screens));
  const auto s = caller.screen();
  EXPECT_EQ(0u, s.find("P\x1b[?25l[two][one]\x1b[?25h")) << s;
}

// A caller who hangs up isn't waited on for the rest of the countdown.
TEST(RunMailerPromptTest, HangUpEndsIt) {
  caller_t caller;
  ASSERT_EQ(0, shutdown(caller.theirs.get(), SHUT_WR));
  wwivd_blocking_t b{};
  b.mailer_seconds = 10;
  const auto start = std::chrono::steady_clock::now();
  mailer_screens_t screens;
  screens.prompt = "P";
  screens.expired = "BYE";
  EXPECT_FALSE(RunMailerPrompt(*caller.conn, b, false, screens));
  EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(2));
  // Nothing is sent once the caller is gone (it would fail on a real hangup).
  EXPECT_EQ("P.", caller.screen());
}

// The whole answer is read, even after a telnet client's own bytes, so no
// ESC is left over to count as a key press.
TEST(DetectAnsiTest, ReadsTheWholeAnswer) {
  caller_t caller;
  caller.type("\xff\xfb\x01\x1b[24;80Rx");
  EXPECT_TRUE(DetectAnsi(*caller.conn, false));
  EXPECT_EQ("x", caller.conn->receive_upto(1, std::chrono::milliseconds(200)));
  EXPECT_EQ("\x1b[6n", caller.screen());
}

TEST(DetectAnsiTest, NoAnswer) {
  caller_t caller;
  EXPECT_FALSE(DetectAnsi(*caller.conn, false, std::chrono::milliseconds(300)));
  // The question is blanked in case the terminal printed it.
  EXPECT_EQ("\x1b[6n\r      \r", caller.screen());
}

namespace {
std::vector<wwivd_matrix_entry_t> two_bbses() {
  wwivd_matrix_entry_t a{};
  a.key = 'A';
  a.name = "Alpha";
  wwivd_matrix_entry_t b{};
  b.key = 'B';
  b.name = "Beta";
  return {a, b};
}
} // namespace

// The matrix_filename screen comes before the menu.
TEST(RunMatrixMenuTest, ScreenThenMenu) {
  caller_t caller;
  caller.type("b");
  const auto picked = RunMatrixMenu(*caller.conn, two_bbses(), false, "WELCOME\r\n");
  ASSERT_TRUE(picked);
  EXPECT_EQ("Beta", picked->name);
  const auto s = caller.screen();
  EXPECT_EQ(0u, s.find("WELCOME\r\nMatrix Logon Menu")) << s;
  EXPECT_NE(std::string::npos, s.find("B) Beta"));
}

// A screen without a final line break doesn't run into the menu header.
TEST(RunMatrixMenuTest, ScreenWithoutLineBreak) {
  caller_t caller;
  caller.type("a");
  EXPECT_TRUE(RunMatrixMenu(*caller.conn, two_bbses(), false, "ART"));
  EXPECT_EQ(0u, caller.screen().find("ART\r\nMatrix Logon Menu"));
}

// wwivd is shutting down: the caller isn't left at the menu.
TEST(RunMatrixMenuTest, Closing) {
  caller_t caller;
  auto asked = 0;
  const auto start = std::chrono::steady_clock::now();
  EXPECT_FALSE(RunMatrixMenu(*caller.conn, two_bbses(), false, "", [&] { return ++asked > 1; }));
  EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(5));
}

TEST(RunMailerPromptTest, Closing) {
  caller_t caller;
  wwivd_blocking_t b{};
  b.mailer_seconds = 30;
  mailer_screens_t screens;
  screens.expired = "BYE";
  const auto start = std::chrono::steady_clock::now();
  auto asked = 0;
  EXPECT_FALSE(RunMailerPrompt(*caller.conn, b, false, screens, [&] { return ++asked > 1; }));
  EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(5));
  EXPECT_EQ(std::string::npos, caller.screen().find("BYE"));
}

TEST(RunMatrixMenuTest, NoScreen) {
  caller_t caller;
  caller.type("!");
  EXPECT_FALSE(RunMatrixMenu(*caller.conn, two_bbses(), false, ""));
  EXPECT_EQ(0u, caller.screen().find("Matrix Logon Menu"));
}

namespace {
// Starts `sleep 30` as the leader of its own process group, as wwivd starts
// a node.
pid_t start_sleeper() {
  const auto pid = fork();
  if (pid == 0) {
    setpgid(0, 0);
    execlp("sleep", "sleep", "30", nullptr);
    _exit(127);
  }
  setpgid(pid, pid);
  return pid;
}

void stop(pid_t pid) {
  kill(-pid, SIGKILL);
  waitpid(pid, nullptr, 0);
}

} // namespace

TEST(NodeProcessTest, IdentifiesItself) {
  const auto me = IdentifyProcess(getpid());
  ASSERT_TRUE(me);
  EXPECT_EQ(getpid(), me->pid);
  EXPECT_NE(0u, me->start_time);
  EXPECT_EQ(me->start_time, IdentifyProcess(getpid())->start_time);
  EXPECT_TRUE(NodeProcessRunning(*me));
}

TEST(NodeProcessTest, RunningThenGone) {
  const auto pid = start_sleeper();
  const auto p = IdentifyProcess(pid);
  ASSERT_TRUE(p);
  EXPECT_TRUE(NodeProcessRunning(*p));
  stop(pid);
  EXPECT_FALSE(IdentifyProcess(pid));
  EXPECT_FALSE(NodeProcessRunning(*p));
}

// The same pid with another start time is a different process.
TEST(NodeProcessTest, ReusedPid) {
  auto me = *IdentifyProcess(getpid());
  me.start_time += 1;
  EXPECT_FALSE(NodeProcessRunning(me));
}

// The shell (the group's leader) can exit while what it started runs on.
TEST(NodeProcessTest, GroupOutlivesItsLeader) {
  // Orphans come to this process, not to a PID 1 that may never reap them
  // (a container without an init), so the test can reap the grandchild.
  ASSERT_EQ(0, prctl(PR_SET_CHILD_SUBREAPER, 1));
  auto not_subreaper = finally([] { prctl(PR_SET_CHILD_SUBREAPER, 0); });
  int fds[2];
  ASSERT_EQ(0, pipe(fds));
  const auto leader = fork();
  if (leader == 0) {
    setpgid(0, 0);
    if (const auto bbs = fork(); bbs == 0) {
      execlp("sleep", "sleep", "30", nullptr);
      _exit(127);
    } else {
      (void)!write(fds[1], &bbs, sizeof bbs);
    }
    _exit(0);
  }
  setpgid(leader, leader);
  pid_t bbs = -1;
  ASSERT_EQ(static_cast<ssize_t>(sizeof bbs), read(fds[0], &bbs, sizeof bbs));
  close(fds[0]);
  close(fds[1]);
  // Until it's reaped, the leader is still there to identify.
  const auto p = IdentifyProcess(leader);
  ASSERT_TRUE(p);
  waitpid(leader, nullptr, 0);

  EXPECT_FALSE(IdentifyProcess(leader));
  EXPECT_TRUE(NodeProcessRunning(*p));
  kill(-leader, SIGKILL);
  EXPECT_EQ(bbs, waitpid(bbs, nullptr, 0));
  EXPECT_FALSE(NodeProcessRunning(*p));
}

// A pid alone (no start time) could be any later process's.
TEST(NodeProcessTest, PidAloneIsNotTrusted) {
  auto me = *IdentifyProcess(getpid());
  EXPECT_TRUE(NodeProcessRunning(me));
  me.start_time = 0;
  EXPECT_FALSE(NodeProcessRunning(me));
}

// From an earlier boot, the same pid and start time are someone else's.
TEST(NodeProcessTest, EarlierBoot) {
  auto me = *IdentifyProcess(getpid());
  EXPECT_FALSE(me.boot_id.empty());
  me.boot_id = "an-earlier-boot";
  EXPECT_FALSE(NodeProcessRunning(me));
}

TEST(ExecCommandAndWaitTest, ReportsTheChildsPid) {
  test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  NodeManager nodes(config, ConnectionType::TELNET);
  const auto out = helper.TempDir() / "pid.txt";
  int started_pid = 0;
  const wwivd_config_t wc{};
  EXPECT_TRUE(ExecCommandAndWait(wc, nodes, fmt::format("echo $$ > '{}'", out.string()), "[test] ",
                                 1, SocketHandle{}, {}, nullptr,
                                 [&](int pid, child_id_t) { started_pid = pid; }));
  TextFile tf(out, "rt");
  ASSERT_TRUE(tf.IsOpen());
  EXPECT_EQ(StrCat(started_pid, "\n"), tf.ReadFileIntoString());
}

// A node left running by an earlier wwivd isn't given out until it exits.
TEST(NodeManagerTest, LeftoverNodeIsKeptUntilItExits) {
  test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  NodeManager nodes(config, ConnectionType::TELNET);
  const auto sem = helper.CreateTempFile("nodeinuse.0", "x");
  const auto pid = start_sleeper();
  nodes.AdoptLeftoverNode(0, *IdentifyProcess(pid), sem);
  EXPECT_EQ(1, nodes.nodes_used());

  EXPECT_FALSE(nodes.AcquireNode("1.2.3.4"));
  EXPECT_TRUE(File::Exists(sem));

  stop(pid);
  // Shown (and counted) as free once it exits, before any caller comes.
  EXPECT_EQ(0, nodes.nodes_used());
  EXPECT_FALSE(File::Exists(sem));
  EXPECT_FALSE(nodes.status_for_copy(0).leftover);
  EXPECT_EQ(0, nodes.AcquireNode("1.2.3.4"));
}

TEST(CheckNodeSemaphoresTest, KeepsOnlyRunningNodes) {
  test::FileHelper helper;
  const Config config(helper.TempDir(), config_t{});
  wwivd_matrix_entry_t bbs{};
  bbs.name = "TEST";
  bbs.start_node = 1;
  bbs.end_node = 3;
  NodeManager nodes(config, bbs);

  const auto running = start_sleeper();
  const auto gone = start_sleeper();
  const auto gone_process = *IdentifyProcess(gone);
  stop(gone);
  const auto write = [&](int node, const std::string& text) {
    TextFile tf(node_file(config, ConnectionType::TELNET, node), "wt");
    tf.Write(text);
  };
  write(1, NodeSemaphoreText("[1] ", "peer", *IdentifyProcess(running)));
  write(2, NodeSemaphoreText("[1] ", "peer", gone_process));
  write(3, "Created by pid: [1] \nremote peer: peer");

  CheckNodeSemaphores(config, nodes);
  EXPECT_TRUE(File::Exists(node_file(config, ConnectionType::TELNET, 1)));
  EXPECT_FALSE(File::Exists(node_file(config, ConnectionType::TELNET, 2)));
  EXPECT_FALSE(File::Exists(node_file(config, ConnectionType::TELNET, 3)));
  EXPECT_EQ(1, nodes.nodes_used());
  EXPECT_TRUE(nodes.status_for_copy(1).leftover);

  EXPECT_EQ(2, nodes.AcquireNode("1.2.3.4"));
  stop(running);
}

#endif // __linux__
