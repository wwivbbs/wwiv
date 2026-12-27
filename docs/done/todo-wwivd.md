# Done: `wwivd/` robustness, code quality, and modern C++

Finished phases moved from `todo-wwivd.md`, newest first.

## Phase 1: socket ownership and hung sessions (#1564)

Tested on Linux and on a Windows BBS.

- [x] **Single owner for each client socket.** The socket for a telnet session was closed in `ExecCommandAndWait`, in `launch_node`'s `finally`, and again by `SocketConnection conn(sock)` in `HandleConnection`. BinkP and the DENY paths closed twice. Between closes, another thread's `accept()` can reuse the number, and the next close hangs up a different caller. Added a move-only `SocketHandle` in `core/net.h` and pass ownership explicitly.
- [x] **Children inherit every socket** *(likely root cause of #1564)*. Windows `CreateProcess(..., bInheritHandles=TRUE, ...)` passed every other caller's socket and the listening sockets to each child. On Unix, `accept()` doesn't set close-on-exec. Fixes:
  - Windows: `STARTUPINFOEX` + `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` with only the caller's socket.
  - Unix: `accept4(SOCK_CLOEXEC)`, close-on-exec on listening sockets, and `posix_spawn_file_actions_adddup2(sock, sock)` to pass the one socket.
- [x] **Pipe mode never tells the BBS the caller hung up** *(likely)*.
  - When the caller hangs up, `socket_pipe_loop_one` returned without closing the data pipe.
  - The outer loop then called `Create()` again and leaked the old handle.
  - `Pipe::peek` couldn't tell "no data" from "broken pipe", so neither side ever saw the other go away.
  - `tv_usec = 100; // 100ms` is 100 µs, so output to the caller went through a 200 ms sleep path.
- [x] `DoMatrixLogon` called `conn.close()` on Quit or timeout, then `HandleConnection` wrote to the closed socket and closed it again.
- [x] `telnet_to` called `in.close()`, which closes the socket, and then the caller closed it again.
- [x] BinkP: when `AcquireNode` failed, the socket was leaked and no `BUSY` was sent.
- [x] `SocketSet::RunOnce` passed `INVALID_SOCKET` to the handler when `accept()` failed (EMFILE under a flood).
- [x] Tested the Windows parts (`wwivd_win.cpp`, `core/pipe_win32.cpp`) on a copy of a real BBS with `builds/win/test-wwivd.ps1`: calls, hangups, BUSY, HTTP and Ctrl-C in socket and pipe mode, and `@telnet:`. Every check passed. (#1915)

## Phase 3: data races and process handling

- [x] `BadIp::Block` wrote the `unordered_set` while other threads called `IsBlocked`, with no lock. Now a `std::shared_mutex`.
- [x] `BlockingHandler` iterated `AutoBlocker::auto_blocked()` without holding `mu_`. Returns a snapshot copy under the lock. (`blocked()`, `escalate_block()` and `Save()` take the lock too.)
- [x] `Color()` kept its state in a `static` that every connection thread shared. (It was also reset to 0 instead of the color just sent, so bold was never turned off.)
- [x] Unix:
  - [x] `signal(SIGCHLD, SIG_IGN)` auto-reaps children, so `waitpid` returned `ECHILD` and the logged exit code was always 0.
  - [x] `bbs_pid` was a non-atomic global overwritten by every spawn, so SIGINT went to the last process started. (Removed: SIGINT now shuts wwivd down like SIGTERM.)
  - [x] The signal handler used `std::cerr`.
  - [x] `sigaction(SIGKILL)` always fails, and every failure message said "SIGINT".
- [x] `SwitchToNonRootUser`: a failed `setuid`/`setgid` is fatal when running as root, and it calls `initgroups`. (It also fails when the user doesn't exist, and checks that root can't be regained.)
- [x] Beginday re-ran every 5 seconds forever if the command failed to update `status.dat`. (`BeginDayRetry` tries the same day again at most once an hour, and logs a warning when `status.dat` wasn't updated.)
- [x] Verify both `SetBlockingMode` helpers. Both were wrong, and together they handed every Windows socket-mode child a non-blocking socket:
  - On Windows, `core/net.cpp` set `FIONBIO=1`, which is *non-blocking*.
  - The anonymous-namespace copy in `socket_connection.cpp` (and `bbs/exec_socket.cpp`) always set `O_NONBLOCK` on Unix, so `RESET_TO_BLOCKING` didn't.
