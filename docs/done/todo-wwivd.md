# Done: `wwivd/` robustness, code quality, and modern C++

Finished phases moved from `todo-wwivd.md`, newest first.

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
