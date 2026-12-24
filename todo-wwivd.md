# TODO: `wwivd/` robustness, code quality, and modern C++

From a review of `wwivd/` (plus the parts of `core/net`, `core/socket_connection`, and `core/pipe` it uses) and the open issues that touch it: #1564, #1640, #1656, #1577, #1594, #1421.

Items marked *(likely)* were found by reading the code and still need a repro.

## Open

### Phase 1: socket ownership and hung sessions (#1564)

- [ ] **Test the Windows parts on a real Windows BBS** (`wwivd_win.cpp`, `core/pipe_win32.cpp`, pipe mode). CI compiles them, but they haven't been run. `builds/win/test-wwivd.ps1` runs them on a copy of a BBS; run it on Windows and fix what fails.

### Phase 2: thread lifetime and shutdown

- [ ] **Windows, socket mode shutdown:** there's no signal to ask the BBS to hang up, so the node is ended with `TerminateProcess` after the grace period, without a clean logoff. Pipe mode is clean, since wwivd owns the socket there.

### Phase 5: issues and features

- [ ] **#1577: country blocking.**
  - Remove the hard-coded nerd.dk hack.
  - Add a `CountryLookup` interface with DNS and CSV implementations (ip2location, ipapi.is, MaxMind lite).
  - The CSV version uses a sorted range vector with `std::ranges::upper_bound` and is reloaded on HUP.
- [ ] **#1594 / #1421: proxy targets.**
  - Generalise `@telnet:` and `telnet_to` into proxy targets (`@telnet:`, `@rlogin:`).
- [ ] **IPv6:** the listener and `GetRemotePeerAddress` use `sockaddr_in` only.
- [ ] **#1790:** warn online callers before shutdown hangs them up.

### Phase 6: modern C++ cleanups

- [ ] Use `std::expected` (C++23) for the block-check and launch results.
- [ ] Use `system_clock::time_point` instead of `time_t` in `NodeStatus` and `auto_blocked_entry_t`.
- [ ] Wrap `std::map<const std::string, std::shared_ptr<NodeManager>>*` in a `NodeManagers` class.
- [ ] `fmt::format` instead of `ostringstream` in `wwivd_non_http.cpp` and `wwivd_unix.cpp`.
- [ ] Move the `WWIV_USE_PIPES` and `_WIN32` blocks in `launch_node` behind a per-platform session bridge.

### Phase 7: tests and the HTTP endpoints

- [ ] Pull the block-check policy into a pure function, and drive `DoMatrixLogon` and `DoMailerMode` through the `Connection` interface plus a `Clock` so tests can fake both.
- [ ] The HTTP endpoints have no authentication and return caller IPs, blocklists, and handles. They're only on 127.0.0.1 unless the sysop sets another address.
- [ ] Add a test for the `/sysop` handler (`builds/win/test-wwivd.ps1` only checks that it answers).

## Done

Finished phases (3) are in `docs/done/todo-wwivd.md`.

### Phase 1: socket ownership and hung sessions (#1564)

Done and tested on Linux. Testing on Windows is still open.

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

### Phase 2: thread lifetime and shutdown

- [x] Client threads and the callout thread were detached and held pointers or references to locals in `Main` (`config`, `c`, `nodes`, `data`, `clock`). SIGTERM led to use after free. Moved to `std::jthread` + `std::stop_token` with a session registry that shutdown can stop and join, and removed the `need_to_exit` and `need_to_reload_config` globals. (`wwivd/sessions.h`; the signal flags now live behind `wwivd/signals.h`.)
- [x] `File::set_current_directory` was called per connection (`launch_cmd`, `HandleConnection`) and raced across threads. The working directory now goes to `posix_spawn` (`addchdir_np`) and `CreateProcess` instead. (OS/2's `DosStartSession` has no directory argument, so it changes directory under a lock.)
- [x] SIGHUP reloads only the callout thread's config copy. Documented in `whatsnew.txt` and logged on HUP.
- [x] Shutdown hangs up on callers who are online. Sockets wwivd still reads (matrix/mailer prompt, `@telnet:` proxy, pipe mode) are shut down. Each child gets SIGHUP to its process group, and the BBS (`bbs/hangup_signal.h`) shuts its socket down and logs the caller off as usual. Any child still running after 10 seconds gets SIGKILL. (Windows socket mode is still open; warning callers first is #1790.)

### Phase 4: correctness bugs

- [x] `AutoBlocker` kept each address's recent connections in a `std::set<time_t>`, so any number of connections in the same second counted as one, and a burst never triggered the auto-block. Now a `multiset`. That exposed a second bug: an address already moved to `badip.txt` started a new auto-block, so `Connection` now refuses it. It also prunes old connections before counting (a stale one made a lone connection count as a burst), and forgets addresses with no recent connections.
- [x] `nets.cpp`: `network_number` only incremented for wwivnet and ftn networks, so `@T` was wrong when an internet or news network came earlier in the list. (Uses `Network::network_number()`.)
- [x] `DoMatrixLogon` hid BBSes that need ANSI from non-ANSI callers but still accepted their key. (`MatrixEntryForKey`.)
- [x] `SysopHandler`'s "last user" was really the highest user number among instances. (Now the last line of `laston.txt`.)
- [x] `consoleHandlerNames[dwCtrlType]` read out of bounds for unexpected values (Windows).
- [x] `use_dns_rbl` / `dns_rbl_server` defaulted to on but were never checked. Removed, with `on_dns_dbl`: every `wwivd.json` says `true`, so adding the check would have started refusing callers on BBSes whose sysop never asked for it. A new version should use a new setting that's off by default, and only count answers in 127.0.0.0/24 as listed: Spamhaus answers 127.255.255.x to queries through public resolvers. (#1915)

### Phase 5: issues and features

- [x] **#1640: node liveness.**
  - [x] `DeleteAllSemaphores` removed `nodeinuse.N` at startup without checking. `CheckNodeSemaphores` now checks the pid recorded in the semaphore file: the file records the node's pid and start time, which tells a reused pid apart better than its name, since the child may be `sh` or the BBS. Its process group counts too. Windows deletes the file when wwivd exits, so there's nothing to check there.
  - [x] A watchdog that kills a child still running a grace period after its socket closed. (`HangupWatchdog`, 60 seconds, in pipe mode. In socket mode wwivd hands the socket over and can't see the hangup.)
  - [x] Keep the Windows process handle rather than the pid. (`Sessions` has kept it since #1791; the watchdog gets it too.)
  - [x] `/instances` (`update_nodes`) overwrote the flag `AcquireNode` used, so polling it could free a node in use. `NodeStatus::acquired` is separate now.
- [x] **#1656: ANSI before the mailer prompt.** Run `check_ansi()` once before `DoMailerMode`. Show `gfiles/wwivd_mailer.{ans,msg}` if present, with an optional countdown at a sysop-chosen X/Y. (Also per-second frames, an expired screen, and the time to wait, all set in wwivconfig's "Fake Mailer Settings".)
- [x] `@telnet:` and `SocketSet` use `poll()` except on Windows and OS/2, since fds ≥ `FD_SETSIZE` are undefined behaviour with `select()`. (`WaitForInput` in `core/net`; an `fd_set` on Windows is a list of sockets, so it doesn't have that limit.) (#1915)

### Phase 6: modern C++ cleanups

- [x] `AcquireNode` returns `std::optional<int>`, and `aquire` is `acquire`. (#1915)
- [x] `ExecCommandAndWait`, `signal_handler`, `BeforeStartServer`, and `SwitchToNonRootUser` are in `wwiv::wwivd`. (#1915)
- [x] `status_line_t`'s fields are initialised (`NodeStatus`'s already were). (#1915)
- [x] `std::erase_if` in the AutoBlocker cleanup, and lambdas instead of `std::bind`. (`nodes_used` already used `count_if`, and `char cmdstr[4000]` was already gone.) (#1915)
- [x] `ParseIpFile` and the good/bad IP lists share `ParseIpLine`, which handles `#` comments and `1.2.3.4#note`. (#1915)

### Phase 7: tests and the HTTP endpoints

- [x] `ips_test.cpp` split out of `wwivd_non_http_test.cpp`. Tests for `NodeManager`, `ConcurrentConnections`, `CreateCommandLine`, `ParseIpLine`, `ParseLastOnFile`, and the JSON handlers. The handler tests found that a CP437 name made `/laston` fail, since JSON must be UTF-8 (`JsonText`). (#1915)
- [x] `http_address` defaults to `127.0.0.1`, also when it's empty. A failed listen is logged, and response bodies aren't. (#1915)
