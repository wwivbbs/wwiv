/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5                            */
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
#include "wwivd/node_process.h"
#include "wwivd/wwivd.h"

#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <string>

#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "core/file.h"
#include "core/inifile.h"
#include "core/log.h"
#include "core/net.h"
#include "core/os.h"
#include "core/scope_exit.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/wwivport.h"
#include "fmt/format.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/vardec.h"
#include "wwivd/node_manager.h"
#include "wwivd/sessions.h"
#include "wwivd/signals.h"

using std::string;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;
using namespace wwiv::os;

extern char **environ;

using namespace wwiv::wwivd;

void signal_handler(int mysignal) {
  // Only async-signal-safe calls in here: the main loop logs the request.
  switch (mysignal) {
  case SIGHUP:
    request_reload();
    break;
  case SIGINT:
  case SIGTERM:
    if (request_exit()) {
      // Asked twice: stop waiting for the callers to be hung up.
      signal(mysignal, SIG_DFL);
      raise(mysignal);
    }
    break;
  default:
    break;
  }
}

void BeforeStartServer() {
  struct sigaction sa {};
  sigfillset(&sa.sa_mask);
  sa.sa_handler = signal_handler;
  for (const auto sig : {SIGHUP, SIGINT, SIGTERM}) {
    if (sigaction(sig, &sa, nullptr) == -1) {
      LOG(ERROR) << "Unable to install signal handler for " << strsignal(sig);
    }
  }
  // SIGCHLD keeps its default, so an exited child stays a zombie until
  // ExecCommandAndWait reaps it: its pid (and process group) can't be
  // reused while shutdown might still signal it, and its exit code is
  // logged.
  // Let the socket library handle EPIPE
  signal(SIGPIPE, SIG_IGN);
}

void wwiv::wwivd::HangupChild(child_process_t child) {
  // ESRCH means the whole group is gone; don't fall back to the pid, which
  // could be reused by then.
  if (kill(-child, SIGHUP) == -1 && errno != ESRCH) {
    kill(child, SIGHUP);
  }
}

void wwiv::wwivd::KillChild(child_process_t child) {
  if (kill(-child, SIGKILL) == -1 && errno != ESRCH) {
    kill(child, SIGKILL);
  }
}

// This boot's id (Linux), or empty.
static std::string boot_id() {
#ifdef __linux__
  std::ifstream f("/proc/sys/kernel/random/boot_id");
  std::string id;
  std::getline(f, id);
  return StringTrim(id);
#else
  return {};
#endif
}

std::optional<wwiv::wwivd::node_process_t> wwiv::wwivd::IdentifyProcess(int pid) {
  if (pid <= 0 || (kill(pid, 0) == -1 && errno != EPERM)) {
    return std::nullopt;
  }
#ifdef __linux__
  // Field 22 of /proc/<pid>/stat is when it started, in clock ticks after
  // boot. Count from the ')' that ends field 2, the command name, since the
  // name itself can hold spaces and parentheses.
  std::ifstream f(fmt::format("/proc/{}/stat", pid));
  std::string stat;
  std::getline(f, stat);
  if (const auto close = stat.rfind(')'); close != std::string::npos) {
    // Fields from 3 on.
    const auto fields = SplitString(stat.substr(close + 1), " ", true);
    std::uint64_t start{};
    if (fields.size() > 19 &&
        std::from_chars(fields[19].data(), fields[19].data() + fields[19].size(), start).ec ==
            std::errc{}) {
      return node_process_t{pid, start, boot_id()};
    }
  }
#endif
  return node_process_t{pid, 0, boot_id()};
}

bool wwiv::wwivd::NodeProcessRunning(const node_process_t& process) {
  // Without a start time, or from an earlier boot (pids start over), the pid
  // could be anyone's.
  if (process.pid <= 0 || process.start_time == 0 || process.boot_id != boot_id()) {
    return false;
  }
  if (const auto now = IdentifyProcess(process.pid)) {
    // A different start time means the pid was reused. Then its process
    // group is gone too: the pid couldn't be reused while the group lived.
    return now->start_time == process.start_time;
  }
  // The shell can be gone while the BBS (or a door) it started runs on in
  // its process group, whose id stays taken until the last of them exits.
  return kill(-process.pid, 0) == 0 || errno == EPERM;
}

bool SwitchToNonRootUser(const std::string& wwiv_user) {
  if (geteuid() != 0) {
    // Only root can change users, and there's no root to give up.
    VLOG(1) << "Not running as root; staying as uid " << getuid();
    return true;
  }

  const auto* pw = getpwnam(wwiv_user.c_str());
  if (pw == nullptr) {
    LOG(ERROR) << "Running as root, but there is no user named '" << wwiv_user
               << "'. Set --wwiv_user (or WWIV_USER) to the user that owns the BBS.";
    return false;
  }
  // Copy these out: getpwnam's result can be overwritten by initgroups.
  const std::string name{pw->pw_name};
  const auto uid = pw->pw_uid;
  const auto gid = pw->pw_gid;
  if (uid == 0 || gid == 0) {
    LOG(ERROR) << "wwiv_user '" << wwiv_user << "' has uid " << uid << " and gid " << gid
               << "; wwivd won't run as root or in the root group. Set --wwiv_user (or "
                  "WWIV_USER) to the user that owns the BBS.";
    return false;
  }

  // Groups first, since only root may change them.
  if (initgroups(name.c_str(), gid) != 0) {
    LOG(ERROR) << "Unable to set the supplementary groups for '" << name
               << "': " << std::strerror(errno);
    return false;
  }
  if (setgid(gid) != 0) {
    LOG(ERROR) << "Unable to call setgid(" << gid << "): " << std::strerror(errno);
    return false;
  }
  if (setuid(uid) != 0) {
    LOG(ERROR) << "Unable to call setuid(" << uid << "): " << std::strerror(errno);
    return false;
  }
  // As root, setuid sets the real, effective and saved uids, so there is no
  // way back. Make sure of it.
  if (geteuid() == 0 || getuid() == 0 || getegid() == 0 || getgid() == 0 || setuid(0) == 0) {
    LOG(ERROR) << "Still able to become root after switching to '" << name << "'.";
    return false;
  }
  LOG(INFO) << "Switched to user '" << name << "' (uid " << uid << ", gid " << gid << ")";
  return true;
}

#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 29))
#define WWIVD_HAVE_SPAWN_ADDCHDIR
#else
// Quotes s for sh, as one word.
static std::string shell_quote(const std::string& s) {
  std::string out{"'"};
  for (const auto c : s) {
    if (c == '\'') {
      out.append("'\\''");
    } else {
      out.push_back(c);
    }
  }
  out.push_back('\'');
  return out;
}
#endif

bool ExecCommandAndWait(const wwivd_config_t& /*wc*/, wwiv::wwivd::NodeManager& node_manager,
                        const std::string& cmd, const std::string& pid, int node_number,
                        SocketHandle sock, const std::filesystem::path& working_dir,
                        Sessions* sessions, const std::function<void(int, child_id_t)>& started) {
  // Its own process group, so a hangup reaches the BBS even when sh
  // doesn't exec it, and whatever it starts.
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  auto destroy_attr = finally([&attr] { posix_spawnattr_destroy(&attr); });
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
  posix_spawnattr_setpgroup(&attr, 0);

  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  auto destroy_actions = finally([&actions] { posix_spawn_file_actions_destroy(&actions); });

  // Not wwivd's stdin. When wwivd runs in a terminal, the child is a
  // background job there (its own process group), and the kernel stops one
  // that changes the terminal's settings. bbs -e opens its local curses
  // screen when stdin is a terminal, so it stopped before doing anything.
  if (sock.get() != STDIN_FILENO) {
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  }

  std::string sh{"sh"};
  std::string dc{"-c"};
  std::string cmdstr{cmd};
  if (!working_dir.empty()) {
    // Only the child changes directory: wwivd's own directory is shared by
    // every thread.
#ifdef WWIVD_HAVE_SPAWN_ADDCHDIR
    posix_spawn_file_actions_addchdir_np(&actions, working_dir.c_str());
#else
    cmdstr = StrCat("cd ", shell_quote(working_dir.string()), " && ", cmd);
#endif
  }
  char* argv[] = {sh.data(), dc.data(), cmdstr.data(), nullptr};
  if (sock) {
    // Client sockets are close-on-exec so that a child never inherits
    // another caller's connection. Pass just this one through.
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 29))
    // dup2 onto the same fd clears FD_CLOEXEC in the child only
    // (POSIX.1-2024; glibc >= 2.29).
    posix_spawn_file_actions_adddup2(&actions, sock.get(), sock.get());
#else
    // Older C libraries: clear it here. The socket is still exposed to a
    // child spawned by another thread in this short window.
    if (const auto flags = fcntl(sock.get(), F_GETFD); flags != -1) {
      fcntl(sock.get(), F_SETFD, flags & ~FD_CLOEXEC);
    }
#endif
  }

  VLOG(2) << pid << "Invoking Command Line (posix_spawn):" << cmd;
  pid_t child_pid = 0;
  const auto ret = posix_spawn(&child_pid, "/bin/sh", &actions, &attr, argv, environ);
  // The child has its own copy now (or failed to start); close ours so the
  // connection drops as soon as the child closes it.
  sock.reset();
  VLOG(2) << "after posix_spawn; ret: " << ret;
  if (ret != 0) {
    // fork failed, or the child couldn't change to working_dir.
    LOG(ERROR) << pid << "Error starting '" << cmd << "' in '" << working_dir.string()
               << "': " << strerror(ret);
    return false;
  }
  // Register and record it first: wwivd could be killed at any moment.
  const auto what = DescribeChild(child_pid, node_number, cmd);
  const auto id = sessions ? sessions->add_child(child_pid, what) : child_id_t{0};
  if (started) {
    started(child_pid, id);
  }
  node_manager.set_pid(node_number, child_pid);
  LOG(INFO) << pid << "Started " << what;
  VLOG(2) << pid << "before waitpid";
  // Wait without reaping, so the pid can't be reused until the child is no
  // longer registered for shutdown to signal.
  siginfo_t info{};
  while (waitid(P_PID, static_cast<id_t>(child_pid), &info, WEXITED | WNOWAIT) == -1 &&
         errno == EINTR) {
  }
  int status = 0;
  const auto reap = [&] {
    while (waitpid(child_pid, &status, 0) == -1) {
      if (errno != EINTR) {
        break;
      }
    }
  };
  if (sessions && sessions->stopping()) {
    // The hangup reaches the shell too, which can exit at once while the
    // BBS it started is still logging the caller off. Wait for the rest of
    // the group; shutdown kills it after the grace period. Once the shell
    // is reaped, the group id still can't be reused while the group has
    // members.
    reap();
    while (kill(-child_pid, 0) == 0 || errno == EPERM) {
      sleep_for(std::chrono::milliseconds(50));
    }
    sessions->remove_child(child_pid);
  } else {
    if (sessions) {
      sessions->remove_child(child_pid);
    }
    reap();
  }
  VLOG(2) << pid << "after waitpid";

  std::ostringstream errs;
  errs << pid;
  if (node_number > 0) {
    errs << "Node #" << node_number << " (pid " << child_pid << ")";
  } else {
    errs << "cmd: " << cmd << " (pid " << child_pid << ")";
  }
  const auto err = errs.str();
  if (WIFEXITED(status)) {
    // Process exited.
    LOG(INFO) << err << " exited with error code: " << WEXITSTATUS(status);
  }
  else if (WIFSIGNALED(status)) {
    LOG(INFO) << err << " killed by signal: " << WTERMSIG(status);
  }
  else if (WIFSTOPPED(status)) {
    LOG(INFO) << err << " stopped by signal: " << WSTOPSIG(status);
  }

  return true;
}
