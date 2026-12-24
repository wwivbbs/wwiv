# TODO: C-isms in `core/` and `bbs/`

**Scope:** about 400 files and 59k lines. `bbs/prot/` (the zmodem/xmodem code) is left out because it is mostly old C and accounts for many of the `extern`, `NULL`, `exit()` and `malloc` hits.

Most of the codebase already uses modern C++ (`[[nodiscard]]`, `std::optional`, `noexcept`, fmt). The problems are concentrated in a few legacy files: `listplus.cpp`, `netsup.cpp`, `multmail.cpp`, `xferovl.cpp`, `dropfile.cpp` and `syschat.cpp`.

Line numbers are as of commit 1be735c8d. Open items were last checked against the code on 2026-12-16.

See also: `todo-claude.md` (structural work that removes many of these), `todo-cpp-modernization.md` (the `core/` side; some items are in both files).

## Next up

1. Remove `BbsAllocA` and the last `strtok` calls. Both are only used in `multmail.cpp` now.
2. Convert the C-string APIs in `core/strings.h` once their callers are gone.

## Open

### P1: Manual memory management → RAII

- [ ] **Remove `BbsAllocA`** (`bbs/bbsutl.cpp:356`). It is a `calloc` wrapper whose callers `free()` by hand. One caller is left:
  - [ ] `multmail.cpp:367` → `std::string`
- [ ] **`bbs/syschat.cpp:64,601-642`:** `static char (*side0)[MAXLEN]` is set with `new[]`/`delete[]`, and there is a dead `if (!side0)` check, since `new` never returns null. Fix: use a local `std::vector<std::string>` passed to `two_way_chat`.
- [ ] **`bbs/message_file.cpp:45`:** `static gati_t* gat = new gati_t[2048]()` is never freed. Fix: use `static std::array<gati_t, 2048>`.
- [ ] **`bbs/subacc.cpp:265`:** `malloc(BUFSIZE)` → `std::vector<char>` or `std::unique_ptr<char[]>`.
- [ ] **`bbs/msgbase1.cpp:111`:** `unique_ptr<char[]>(new char[...])` → `std::make_unique<char[]>`, or better a `std::string`.
- [ ] **`.reset(new X)` → `std::make_unique`:**
  - `core/log.cpp:210-211`
  - `bbs/xinit.cpp:499`
  - `bbs/xferovl1.cpp:291`
  - `bbs/wqscn.cpp:34`
  - `bbs/subacc.cpp:64`, `bbs/ssh.cpp:360`, `bbs/save_qscan.cpp:31`
  - `bbs/application.cpp:972-994`: `reset_local_io` should take a `std::unique_ptr`.

### P2: C strings and C library calls

- [ ] **`strtok`.** It is not reentrant and depends on hidden global state. Fix: use `wwiv::strings::SplitString`, or a `std::string_view` tokenizer.
  - [ ] `multmail.cpp:186-197` (worst: it keeps the tokenizer state in `static char* mml_s` across calls of `oneuser()`)
- [ ] **Raw `strcpy`/`strcat`/`sprintf`:** concentrated in `listplus.cpp`, `netsup.cpp`, `gfiles.cpp`, `dropfile.cpp`, `syschat.cpp`, `readmail.cpp` and `sysopf.cpp`. Many hits in `application.cpp` are already the safe `fmt::sprintf`.
- [ ] **`char*` in/out parameters:**
  - `lpfunc.cpp`, `newuser.cpp`, `basic/*.cpp`.
  - Fix: use `const std::string&` / `std::string_view` for input and return values for output.
- [ ] **Fixed `char[N]` locals (~100):** mainly `dropfile.cpp`, `multmail.cpp`, and `lilo.cpp:85` (`static char g_szLastLoginDate[9]`).
- [ ] **`core/strings.h`** still exposes C-string APIs that keep these patterns alive. Deprecate them once their callers are converted:
  - `stripcolors(const char*) → char*`
  - `properize(char*)`
  - `StringTrim(char*)`
  - `strupr`, `strrev`, `strcasestr`
  - the `char*` overloads of `IsEquals`/`iequals`/`StringCompare`
- [ ] **`std::string*` out-params:** `StringTrim(std::string*)`, `StringReplace`, `inli(std::string*, std::string*, …)`, `make_abs_cmd(…, std::string* out)`, `modify_extended_description`. Fix: return by value or use references. For `ReadLine(std::string*)`, consider `std::optional<std::string>`.
- [ ] **`atoi`** silently returns 0 on bad input. Two sites left: `core/datetime.cpp:63,65`. Fix: use `to_number<T>` or `parse_number<T>`.

### P3: Global and static mutable state

- [ ] **Statics that act like globals.** Each should become a member of a small class or of the `Session`/`Context`:
  - `syschat.cpp:63-66`
  - `multmail.cpp:185-186`
  - `subacc.cpp:50-51` (`static unique_ptr<File>` plus `static char subdat_fn[MAX_PATH]`)
  - `wqscn.cpp:30`
  - `instmsg.cpp:47-51`
  - `listplus.cpp:73-76`
  - `qwk/qwk_mail_packet.cpp:69`
  - `wfc.cpp:79`
  - `conf.cpp:49`
  - `core/wfndfile_unix.cpp:37` (`static std::string s_path`, so `FindFiles` is not reentrant)
- [ ] **`extern` globals in headers:**
  - `bbs/crc.h:27` (`extern uint16_t crc`)
  - `bbs/listplus.h:25,79` (`foundany`, `lp_config`)
  - `bbs/lpfunc.cpp`, `utility.cpp`, `srsend.cpp`, `xferovl1.cpp`
- [ ] **Architectural (long term, not a quick fix):** about 3,800 `a()->` and 4,500 `bout.`/`bin.` uses form a service locator that makes most of `bbs/` hard to unit test. Do this gradually: pass `Context&`/`Output&` into new and refactored functions instead of reaching for `a()`. Tracked as #3 in `todo-claude.md`.

### P4: Smaller idiom and cleanup items

- [ ] **Functions returning `int` 0/1 used as bool:** `check_ansi`, `check_lines_needed`, `prep_search_rec`, `search_criteria`, and many in `listplus.cpp`. Return `bool`, or an `enum class` when there are more than two outcomes. Also `int ok1 = 0` flags → `bool`.
- [ ] **`goto`:** `lpfunc.cpp` (3), `listplus.cpp`, `dropfile.cpp`. Usually replaceable with an early return or a helper function.
- [ ] **`typedef` → `using`:** `core/findfiles.h:48-50`, `core/graphs.h:41`, `core/net.h:153`.
- [ ] **Object-like `#define` constants** in `core/file.h`, `core/net.h` and `bbs/qwk/qwk.h` → `constexpr`.
- [ ] **`catch (...)` that silently returns `{}`:** `core/strings.h` (`StrCat`), `core/strings.cpp:387`, `core/textfile.cpp:196`, `core/inifile.cpp:185`. At minimum log the error; better, don't mark the function `noexcept` if it can fail.
- [ ] **`std::endl` (~50 in `core/` and `bbs/`)** → `'\n'` unless a flush is actually wanted.
- [ ] **`listplus.cpp:73`:** `static char _on_[] = "ON!"` should be `constexpr std::string_view`. Identifiers starting with `_` at namespace scope are reserved.
- [ ] **Header guards (optional):** 158 `#ifndef INCLUDED_…` guards and no `#pragma once`. This is only a consistency choice; skip it unless the churn is wanted.

## Done

P0 (memory-safety bugs) is finished; see `docs/done/todo-c-isms.md`.

### P1

- [x] **`core/os_win.cpp:98`:** `calloc`/`free` for `SYMBOL_INFO`. Done in `todo-cpp-modernization.md` Phase 3 (`SYMBOL_INFO_PACKAGE` on the stack).
- [x] **`bbs/chat.cpp`:** rewritten as a `ChatRoom` class, with no statics or fixed buffers (which covered its P2 and P3 items too). `chat_test.cpp` drives it with typed lines. (#PRNUM)
- [x] **`BbsAllocA` in `voteedit.cpp` and `diredit.cpp`** → `std::vector`. (#PRNUM)

### P2

- [x] **`strtok` in `xferovl.cpp` and `dropfile.cpp`** (with their P0 fixes).
- [x] **`strtok` in `bbsutl1.cpp`, `newuser.cpp` and `subreq.cpp`.** `subreq.cpp` also overflowed a 100-byte buffer on the stack when a description in `subs.lst` was longer than that. (#PRNUM)
- [x] **`core/datetime.cpp`:** `localtime`/`asctime` were not thread-safe, and the code wrote through the pointer `localtime` returned. Now `localtime_r`/`localtime_s` and `asctime_r`/`asctime_s`.
- [x] **`atoi`:** down from 8 sites to 2 (see Open).

### P4

- [x] **`using namespace std;` in 22 `.cpp` files:** none left in `core/` or `bbs/`.
- [x] **`core/strings.h` `StrCat`** was O(n²); now a fold expression over one stream (`todo-cpp-modernization.md` Phase 2).
