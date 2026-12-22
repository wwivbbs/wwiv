# TODO: `wwivd/` robustness, code quality, and modern C++

From a review of `wwivd/` (plus the parts of `core/net`, `core/socket_connection`, and `core/pipe` it uses) and the open issues that touch it: #1564, #1640, #1656, #1577, #1594, #1421.

Items marked *(likely)* were found by reading the code and still need a repro.

## Open

### Phase 1: socket ownership and hung sessions (#1564)

- [ ] **Test the Windows parts on a real Windows BBS** (`wwivd_win.cpp`, `core/pipe_win32.cpp`, pipe mode). CI compiles them, but they haven't been run.

### Phase 2: thread lifetime and shutdown

- [ ] **Windows, socket mode shutdown:** there's no signal to ask the BBS to hang up, so the node is ended with `TerminateProcess` after the grace period, without a clean logoff. Pipe mode is clean, since wwivd owns the socket there.

### Phase 4: correctness bugs

- [ ] `use_dns_rbl` / `dns_rbl_server` default to on but are never checked. Implement the check or remove the setting.

### Phase 5: issues and features

- [ ] **#1577: country blocking.**
  - Remove the hard-coded nerd.dk hack.
  - Add a `CountryLookup` interface with DNS and CSV implementations (ip2location, ipapi.is, MaxMind lite).
  - The CSV version uses a sorted range vector with `std::ranges::upper_bound` and is reloaded on HUP.
- [ ] **#1594 / #1421: proxy targets.**
  - Generalise `@telnet:` and `telnet_to` into proxy targets (`@telnet:`, `@rlogin:`).
  - Use `poll()` instead of `select()`, since fds ≥ `FD_SETSIZE` are undefined behaviour with `select()`.
- [ ] **IPv6:** the listener and `GetRemotePeerAddress` use `sockaddr_in` only.
- [ ] **#1790:** warn online callers before shutdown hangs them up.

### Phase 6: modern C++ cleanups

- [ ] `std::optional<int> AcquireNode(peer)` instead of an `int&` out-parameter. Add `[[nodiscard]]` and fix the `aquire` spelling.
- [ ] Use `std::expected` (C++23) for the block-check and launch results.
- [ ] Move `ExecCommandAndWait`, `signal_handler`, `BeforeStartServer`, and `SwitchToNonRootUser` into `wwiv::wwivd`.
- [ ] Initialise `NodeStatus::pid` and `connection_time`, and `status_line_t`'s fields.
- [ ] Use `system_clock::time_point` instead of `time_t` in `NodeStatus` and `auto_blocked_entry_t`.
- [ ] Wrap `std::map<const std::string, std::shared_ptr<NodeManager>>*` in a `NodeManagers` class.
- [ ] `std::erase_if` in the AutoBlocker cleanup loops, `std::ranges::count_if` in `nodes_used`, lambdas instead of `std::bind`, and `fmt::format` instead of `ostringstream`.
- [ ] `char cmdstr[4000]` plus `to_char_array` silently truncates. Use `std::string::data()`.
- [ ] `ParseIpFile`:
  - It builds a `std::regex` for every line.
  - `sscanf` and `mktime` sit inside a `catch (...)` that can never fire.
  - It duplicates `LoadLinesIntoSet`, which doesn't handle `#` comments or `1.2.3.4#note`.
- [ ] Move the `WWIV_USE_PIPES` and `_WIN32` blocks in `launch_node` behind a per-platform session bridge.

### Phase 7: tests and the HTTP endpoints

- [ ] Rename `wwivd_non_http_test.cpp` to `ips_test.cpp`. Add tests for `NodeManager`, `ConcurrentConnections`, `CreateCommandLine`, `ParseIpFile`, `ParseLastOnFile`, and the JSON handlers.
- [ ] Pull the block-check policy into a pure function, and drive `DoMatrixLogon` and `DoMailerMode` through the `Connection` interface plus a `Clock` so tests can fake both.
- [ ] HTTP endpoints:
  - They have no authentication and return caller IPs, blocklists, and handles.
  - Default `http_address` to `127.0.0.1`.
  - Log when `listen()` fails.
  - Stop logging every response body at VLOG(1).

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

### Phase 5: issues and features

- [x] **#1640: node liveness.**
  - [x] `DeleteAllSemaphores` removed `nodeinuse.N` at startup without checking. `CheckNodeSemaphores` now checks the pid recorded in the semaphore file: the file records the node's pid and start time, which tells a reused pid apart better than its name, since the child may be `sh` or the BBS. Its process group counts too. Windows deletes the file when wwivd exits, so there's nothing to check there.
  - [x] A watchdog that kills a child still running a grace period after its socket closed. (`HangupWatchdog`, 60 seconds, in pipe mode. In socket mode wwivd hands the socket over and can't see the hangup.)
  - [x] Keep the Windows process handle rather than the pid. (`Sessions` has kept it since #1791; the watchdog gets it too.)
  - [x] `/instances` (`update_nodes`) overwrote the flag `AcquireNode` used, so polling it could free a node in use. `NodeStatus::acquired` is separate now.
- [x] **#1656: ANSI before the mailer prompt.** Run `check_ansi()` once before `DoMailerMode`. Show `gfiles/wwivd_mailer.{ans,msg}` if present, with an optional countdown at a sysop-chosen X/Y. (Also per-second frames, an expired screen, and the time to wait, all set in wwivconfig's "Fake Mailer Settings".)
