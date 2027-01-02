# AGENTS.md

WWIV is a C++23 BBS with its own networking stack (WWIVnet, FidoNet/FTN, BinkP). Builds on Windows (32-bit x86 MSVC only, Visual Studio 2022 17.14+), Linux (GCC 14+), and partially OS/2.

## Build and test

Required submodules (`vcpkg`, `deps/pdcurses`, `deps/cryptlib`): `git submodule update --init --recursive`. First configure builds vcpkg deps (fmt, cereal, cpp-httplib, mbedtls, nlohmann-json, gtest) and takes several minutes—not hung.

```bash
cmake --preset linux-debug                 # configure into _build/linux-debug
cmake --build --preset linux-debug         # build everything
cmake --build --preset linux-debug --target bbs_tests   # build one target
ctest --preset linux-debug                 # run all tests
ctest --preset linux-debug -LE integration # skip slow SSH integration test
ctest --preset linux-debug -R 'EmailTest'  # run tests matching a regex
_build/linux-debug/sdk/sdk_tests --gtest_filter='NamesTest.*'   # run a gtest binary directly
```

Windows uses `windows-x86-debug` / `windows-x86-release` from an *x86* Native Tools prompt (x64 causes link errors). Don't run `cmake` builds concurrently across multiple subagents—it saturates the VM CPU.

- Test binaries (`_build/<preset>/<dir>/`): `core_tests`, `sdk_tests`, `common_tests`, `bbs_tests`, `fsed_tests`, `net_core_tests`, `binkp_tests`, `networkf_tests`, `wwivconfig_tests`, `wwivd_tests`, plus `wwivbasic_tests` (when `WWIV_WWIVBASIC` is on).
- Unit tests sit next to code as `*_test.cpp` and must be added to that directory's `CMakeLists.txt`. When running `core_tests` or `sdk_tests` directly, pass `--wwiv_testdata=<repo>/<dir>/testdata` (ctest passes it; without it, testdata tests skip).
- Key CMake options: `WWIV_SSH=cryptlib|libssh|deucessh|off` (SSH library, default cryptlib; the `*-debug-libssh` and `*-debug-deucessh` presets build with the others, and `bbs/ssh.cpp` is shared by `ssh_cryptlib.cpp`, `ssh_libssh.cpp` and `ssh_deucessh.cpp`), `WWIV_WWIVBASIC` (build `wwivbasic/` and `bbs/basic/next/`; on by default except on OS/2—turn it off to skip the ANTLR runtime, and the BBS can't run scripts), `WWIV_INSTALL=ON` + `WWIV_ZIP_INSTALL_FILES=ON` (packaging and `data.zip`/`inifiles.zip` for wwivconfig; on in `*-release` presets).
- CI (`.github/workflows/pr-build.yml`) builds and tests `linux-debug`, `windows-x86-debug` and their `-libssh` and `-deucessh` variants with `-DWWIVBASIC_GENERATE_PARSER=OFF`. Windows is 32-bit x86—watch `size_t`/`int64_t` assumptions.
- Style & gotchas: `.clang-format` (LLVM, 2-space indent, 100 cols, left-aligned pointers); most targets use `-Wall -Wextra` / `/W4` (`set_max_warnings`). Include `"core/wwiv_windows.h"` instead of `<windows.h>`. Preserve each file's existing line endings—some files (e.g. `CMakeLists.txt`, `core/command_line.h`) use CRLF.

## TODO files

The `todo*.md` files in the repo root track planned work; the table at the top of `todo.md` lists them. Keep them current in the same change as the work, not as a separate cleanup:

- Each file has **Open** at the top and **Done** at the bottom, under matching phase/section headings. When you finish an item, check it off (`- [x]`), move it to Done, and add the PR number. Keep what the next person needs to know (why a different fix was chosen, what it uncovered).
- If you finish only part of an item, split it: the finished part goes to Done, and the rest stays in Open with enough context to stand alone.
- When every item in a phase or section is done, move that whole section to `docs/done/<same file name>` (newest at the top). When a todo file has no open items left, move all of it there and drop its row from `todo.md`.
- Keep each item in one file. If another file covers the same thing, link to it instead of copying it, so the two can't drift.
- Items go stale. Check an open item against the code before starting it; if it's already done, move it to Done and say so.

## Architecture

Includes are rooted at the repo root (`#include "core/strings.h"`). Libraries, roughly bottom-up:

- **`core/`**: platform-independent utilities (no WWIV domain knowledge): `File`/`TextFile`, strings, logging, `command_line`, ini/JSON, sockets, `Clock`/`FakeClock`, expression parser. Platform files use `*_unix.cpp` / `*_win32.cpp` (or `*_win.cpp`) / `*_os2.cpp`. Shared gtest fixtures live in `core/test/`. When modernizing or hardening `core/`, follow `todo-cpp-modernization.md`.
- **`localui/`, `local_io/`**: local console UI and I/O (curses/PDCurses, plus native Win32 console in `local_io`).
- **`sdk/`**: WWIV data model and on-disk formats. `vardec.h` defines `#pragma pack(1)` legacy structs—do not change their binary layout. Users (`user.lst`) and names (`names.lst`) use these binary records; config, subs, dirs, chains, gfiles, menus, networks, and conferences serialize with cereal (`*_cereal.h`). Subdirs: `msgapi/` (`type2_text`, `email_wwiv`), `files/`, `fido/`, `net/`, `acs/`, `menus/`, `conf/`. Tools should access BBS data through `sdk/`.
- **`common/`**: session layer shared by `bbs` and tools: `Context`/`SessionContext` (`context.h`), `Output`/`Input` (globals `bout`/`bin`), remote I/O (socket/pipe), pipe-code expressions, printfile, menu helpers (`menus/`), message editor data.
- **`bbs/`**: built as `bbs_lib` + `bbs_main.cpp` (`bbs`). Global session `Application` (`application.h`) via `a()`; I/O via `bout`/`bin`. Most code is free functions in DOS-overlay-named files (`bbsovl1/2/3`, `bbsutl*`, `xferovl*`)—search by symbol, not filename. Subdirs: `menus/`, `qwk/`, `basic/`, `prot/` (legacy C zmodem/xmodem).
- **`fsed/`**: full-screen editor library used by `bbs` and standalone `wwivfsed/`.
- **`net_core/`, `binkp/`, `network*/`, `lnet/`**: networking. `network` dispatches; `networkb` handles BinkP (via `binkp/`); `networkc` drives inbound processing; `network1` splits pending packets into outbound/`local.net`; `network2` imports mail/posts; `network3` rebuilds node/routing files; `networkf` handles FTN import/export; `networkt` processes FTN TIC echoes; `lnet` is a packet viewer.
- **`wwivconfig/`** (sysop config TUI), **`wwivd/`** (telnet/SSH daemon launching `bbs`), **`wwivutil/`** (CLI subcommands).
- **Scripting**: `wwivbasic/` is the ANTLR-based BASIC interpreter—read `wwivbasic/AGENTS.md` before working there. It may depend only on `core/`; its BBS bindings, `NextEngine` and the script debugger live in `bbs/basic/next/`, and `bbs/basic/basic.h` has `RunBasicScript`.
- **`install/`** (packaged data/menus/gfiles/scripts/platform files), **`builds/`** (CI/release scripts and prereq checkers).

## Direction for `bbs/` changes

See `todo-claude.md` and `todo-c-isms.md`. When touching `bbs/`:

- Call `a()` only in top-level code, such as menu commands. Pass new/refactored functions below that what they use (`const Config&`, `User&`, `const Network&`, …) and an output/input interface, instead of having them call `a()`, `bout`, or `bin`—incrementally, file by file.
  - Pass `Context&` to code that also runs outside the BBS (`common/`, `fsed/`). Don't add to `Context` just to avoid `a()`; it would become a second `Application`.
  - Prefer an argument to changing the "current" net, sub or dir on `a()`. If you must change one, restore it with `finally()` (`core/scope_exit.h`), so that an early return can't skip that.
  - For a feature that keeps state, use a small class that takes `Application&`, `Output&` and `Input&` once, like `ChatRoom` in `chat.cpp`.
- Don't extend `bbs/` copies of `sdk/` data-layer code (`message_file.cpp`/`subacc.cpp` vs `sdk/msgapi/type2_text`; `readmail.cpp`/`email.cpp`/`attach.cpp`/`multmail.cpp` vs `sdk/msgapi/email_wwiv`). Migrate callers onto `sdk/msgapi`, and keep raw `Read(&rec, sizeof rec)` of `vardec.h` structs inside `sdk/`.
- When changing how `sdk/msgapi` (or the BBS's reader) reads message text, keep `bbs/msgapi_legacy_compare_test.cpp` passing, and if you have a real BBS, run `_build/<preset>/bbs/msgcompare <bbsdir>`. It reads every post with both the BBS's reader and `sdk/msgapi` and reports where they differ. It works on a copy, so `<bbsdir>` is never modified.
- Add characterization tests before refactoring a `bbs/` module.
- Replace C-isms (`strcpy`/`sprintf` into fixed buffers, `calloc`/`BbsAllocA`, raw `new`) with `std::string`, `fmt::format`, and RAII containers as you go.
