# TODO: Modernizing `core/` to C++23

**Goal:** Now that Linux requires GCC 14 and Windows requires Visual Studio 2022 17.14, use what the C++20/23 standard library offers in place of `core/`'s own helpers, and make the foundations everything else is built on safer.

**Platforms:** Linux (GCC 14+), OS/2 (GCC 15) and Windows (Visual Studio 2022 17.14) all ship the C++23 standard library, so nothing below needs a fallback.

Some items overlap with `todo-c-isms.md`; they are cross-referenced. Check them off in both files.

Line numbers are as of commit 11adbaf.

## Phase 0: Compiler minimum

- [x] **Require Visual Studio 2022 17.14 (`_MSC_VER` 1944).** It is the Visual Studio 2022 LTS release and supports the same platforms as 17.2. It brings `std::expected` with its monadic operations (17.6+), `std::print`, and the rest of the C++23 library. Updated in `core/wwivport.h`, `cmake/Common.cmake`, `builds/win/check-prereqs.ps1` and `README.md`.

## Phase 1: Bugs (fix first, each with a regression test)

- [x] **`core/strings.cpp:554` `strrev` (non-Windows) corrupts its input.** It copies *from* an uninitialized `szTempBuffer` into `s`, then `strcpy`s the garbage back. Used by `bbs/xferovl1.cpp:162` (extended descriptions), so it is broken on Linux. `CHECK_LE(str, 255)` also lets a 255-character string overflow the 255-byte buffer. Fix: `std::reverse`.
- [x] **`core/strings.h:77` `to_char_array` behaves differently on each platform.**
  - On MSVC, `strncpy_s(out, src, SIZE)` with a source that is too long calls the invalid-parameter handler, which crashes release builds too. On Linux, it truncates.
  - It returns `s.size() <= SIZE`, which is off by one: a string of exactly `SIZE` characters loses its last character but reports success.
  - Fixed by the `s.copy()` version in Phase 2.
- [x] **`core/strings.h:261,277` `to_number` can return 0 for valid input.**
  - `errno` is not reset before `strtol`/`strtoul`, so an `ERANGE` left over from any earlier call makes a valid number come back as 0.
  - `strtoul("-1")` wraps around to a huge value.
  - `long` is 32-bit on Windows, so `to_number<int64_t>` truncates.
  - Fixed in place: `strtoll`/`strtoull` with no `errno` check (overflow saturates), and a leading `-` gives 0 for unsigned types. Prefix parsing and saturation are unchanged.
- [x] **`core/log.h:65,103` `CHECK` and `LOG_IF` expand to a bare `if`.** In `if (a) CHECK(x); else foo();` the `else` binds to the `CHECK`. Fix: use glog's `!(cond) ? (void)0 : LogMessageVoidify() & stream` form.
- [x] **`core/scope_exit.h:50,56` move operations are broken.** No current code moves a `ScopeExit`, so this is latent. (With a lambda, the old move operations didn't even compile.)
  - The move constructor leaves `other.invoke_` true, so the moved-from guard calls an empty `std::function` in its destructor, which throws inside a `noexcept` destructor and terminates.
  - The move assignment does `fn_(std::move(other.fn_))`, which *calls* the function instead of assigning it.
- [x] **`core/uuid.cpp:140` UUIDs have only 32 bits of entropy.** A new `mt19937` is seeded from a single 32-bit `random_device` value on every call, so there are only 2³² possible UUIDs and a collision is expected after about 65k. Fix: take the four 32-bit words directly from `rd_()`.
- [x] **`core/ip_address.cpp`:**
  - Line 70: `std::string s = inet_ntop(...)` is undefined behaviour when `inet_ntop` returns null.
  - Line 59 / `core/ip_address.h:30`: `ip_address(char* data)` reads 16 bytes from a pointer with no size. Fixed: it takes `std::array<uint8_t, 16>`.
- [x] **Signed `char` passed to `<cctype>`.** Undefined behaviour for CP437 bytes above 0x7F, and an assertion in the MSVC debug CRT. Fix: one `unsigned char` helper (`StringUpperCase` already does this right), used everywhere:
  - `iequals` (`core/strings.cpp:75`)
  - `ifind_first` (`core/strings.cpp:526`)
  - `IsColorCode` (`core/strings.cpp:388`)
  - `stripcolors` (`core/strings.cpp:438`)
  - `to_upper_case` / `to_lower_case` (`core/strings.h:246`), and so `properize`.
  - Also `core/command_line.cpp`, `core/datetime.cpp`, `core/uuid.cpp`, `core/parser/ast.cpp` and `core/parser/lexer.cpp`.
- [x] **`core/strings.cpp:401` `char* stripcolors(const char*)`** returns a `static char[255]`. It is not thread-safe (wwivd runs threads), and long input overflows it. Fixed with a `thread_local std::string`; the C-string API itself is still tracked in `todo-c-isms.md`.
- [ ] **`to_number<float>` truncates and mangles zero** (`sdk/net/connect.cpp:55`, the only caller). The signed overload parses with `strtoll`, so `"1.50"` is 1, and because `numeric_limits<float>::min()` is the smallest *positive* float, 0 comes back as about 1.2e-38. Fix: a floating-point overload using `strtod`, or have `connect.cpp` parse the cost itself. This changes how WWIVnet route costs are read, so check what values `connect.net` files use first.

## Phase 2: High-traffic helpers (same signatures, safer insides)

- [x] **`to_char_array` family on `std::string::copy`.** Take `std::string_view`, copy with a bound, then zero-pad the rest like `strncpy` does, so `vardec.h` records written to disk carry no stale bytes. Same behaviour on every platform; about 140 call sites keep compiling.

  ```cpp
  template <std::size_t N>
  [[nodiscard]] bool to_char_array(char (&out)[N], std::string_view s) noexcept {
    const auto n = s.copy(out, N - 1);   // bounded, never asserts
    std::fill(out + n, out + N, '\0');   // terminate + zero-pad like strncpy
    return s.size() < N;                 // true only if nothing was truncated
  }

  template <std::size_t N>  // fixed-width fields with no terminator
  [[nodiscard]] bool to_char_array_no_null(char (&out)[N], std::string_view s) noexcept {
    const auto n = s.copy(out, N);
    std::fill(out + n, out + N, '\0');
    return s.size() <= N;
  }
  ```

  - [x] `to_char_array`
  - [x] `to_char_array_no_null`
  - [x] `to_char_array_trim` (becomes the same as `to_char_array`)
  - [ ] Decide on `[[nodiscard]]`: it flags every caller that ignores truncation. Either fix the callers or cast to `void` where truncation is intended.
- [x] **Add `from_char_array(const char (&in)[N]) -> std::string_view`** using `std::find(in, in + N, '\0')`.
  - [ ] Use it in place of `std::string(rec.field)`, which reads past the end when a field fills all `N` bytes.
- [x] **Strict number parsing on `std::from_chars`.** No `errno`, no locale, and the right range for every integer type.
  - **Keep `to_number`'s current behavior:** it parses a leading number and ignores the rest (`date_to_daten` passes all of `"MM/DD/YY"` to get the month, `core/datetime.cpp:62`), returns 0 when there are no digits, and saturates at the type's limits (`core/strings_test.cpp:179-195`). Its bugs were fixed in place in Phase 1 (`strtoll`/`strtoull`).
  - **Added `parse_number<T>`**, returning `std::optional<T>`, on `std::from_chars`. It requires the whole string to be a number and rejects out-of-range values. Use it in new code, and move callers over one by one where strictness is wanted.
  - [ ] Then convert the `atoi` calls (see `todo-c-isms.md`, e.g. `core/datetime.cpp:63,65`).
- [x] **`StrCat` as a fold expression** (`core/strings.h:51`, about 450 uses). It builds a new `ostringstream` for each argument, recursively, which is quadratic. Use `(ss << ... << args)` on one stream. Also in `todo-c-isms.md`.
  - **This is not a drop-in change for manipulators.** Today each argument after the first goes into its own stream, so stream state doesn't carry over: `StrCat(std::hex, 255)` gives `"255"`, but a single stream gives `"ff"`. The same applies to any `operator<<` that changes stream flags.
  - Before switching, find any callers that pass manipulators (`std::hex`, `std::setw`, `std::setfill`, `std::fixed`, `std::setprecision`, ...) or flag-changing types, and add characterization tests for them. Done: no caller passes a manipulator and no `operator<<` in the tree changes stream flags, so no output changes. `StrCat_Manipulators` documents the new behaviour.
  - Don't swap it for `fmt::format("{}{}")` either: `char`/`int8_t` and types with only `operator<<` print differently.

## Phase 3: Use the standard library's versions

- [x] **`starts_with` / `ends_with`** (`core/strings.cpp:154`, about 88 callers) → C++20 members `s.starts_with(x)` / `s.ends_with(x)`. Then remove the free functions. Also removed the private copy in `fsed/spell_text.cpp`.
- [x] **`wwiv::strings::contains`** (`core/strings.h:299`) → `s.contains(x)` (C++23). Its own comment points to P1679, which added it.
- [x] **`wwiv::stl::contains` for maps** (`core/stl.h`) → `m.contains(k)` (C++20). Keep the sequence version, or use `std::ranges::contains` (C++23). The sequence version stays. `m.contains` uses the map's comparator, so maps keyed with `ci_less` still look up case-insensitively.
- [x] **`enable_if` templates** (`core/strings.h:245-290`) → concepts: `std::unsigned_integral`, `std::convertible_to<char>`. The signed `to_number` uses `requires std::is_signed_v<T>` rather than `std::signed_integral`, because `sdk/net/connect.cpp` still calls `to_number<float>` (see Phase 1). Switch it once that's fixed.
- [x] **`SplitString`** (`core/strings.cpp:121`) copies the remaining string for every token (`s = s.substr(found + 1)`), which is quadratic. Rewrote it with `std::string_view` and positions. `SplitString_MatchesOldImplementation` checks it against the old code for every string of up to 6 characters.
- [x] **`SplitOnce` / `SplitOnceLast`** return `std::tuple` → `std::pair`.
- [x] **`JoinStrings`**: call `reserve` first. Don't replace it with `std::views::join_with`: `JoinStrings` adds `end_of_line` after *every* line, including the last (`core/strings.cpp:310-316`), while `join_with` only puts it between elements. Message serialization relies on that trailing newline (`WWIVParsedMessageTest.ToString_StaysSingleLine`).
- [x] **`stl::size_int32` / `size_uint32` / `size_int16` / `size_int8`** → `stl::size_as<T>(c)`, built on `stl::checked_narrow<T>(v)`, which uses `std::in_range<T>` (C++20).
- [x] **`EventBus`** (`core/eventbus.h:43`):
  - Key handlers by `std::type_index` instead of `typeid(T).name()`.
  - Replace `callable_traits<H>::argc` with a `requires { h(); }` check, then remove the vendored `core/callable/` library.
  - Replace `std::bind` with a lambda.
- [x] **`DataFile`** (`core/datafile.h`):
  - `number_of_records()` casts to `int` but returns `ssize_t`.
  - `&records[0]` → `records.data()`, or take `std::span<RECORD>`.
  - Add `static_assert(std::is_trivially_copyable_v<RECORD>)` to protect the `vardec.h` binary records.
- [x] **`File::freespace_for_path`** (`core/file.h:236`) returns `long`, which is 32-bit on Windows and overflows past 2 TB. It now returns `int64_t` (signed, so callers' signed comparisons don't warn).
- [ ] **Small C-isms:**
  - [x] `sprintf` in `core/os_unix.cpp:61` → `fmt::format`. Its `fscanf` also left garbage in the version for kernel releases like `6.18.44-fc-v1607` and didn't check `fopen`; it now shows just the leading version number (`Linux 6.18.44`).
  - [x] `calloc`/`free` in `core/os_win.cpp:98` → dbghelp's `SYMBOL_INFO_PACKAGE` on the stack (also in `todo-c-isms.md`). Also set `IMAGEHLP_LINE64::SizeOfStruct`, which `SymGetLineFromAddr64` needs.
  - [x] Look for manual byte swapping and type punning in `core/md5.cpp`, `core/crc32.cpp` and `core/net.cpp` → `std::byteswap`, `std::bit_cast`. Nothing to change: `md5.cpp` encodes little-endian with shifts, which is correct on any byte order (`std::byteswap` would make it depend on the host), and the casts in `net.cpp` are the BSD sockets API's `sockaddr` idiom.
  - [ ] Use `std::to_underlying` for enum-to-integer casts.
  - [x] Remove the empty `core/strings-ng.h`.

## Phase 4: `string_view` parameters and sanitizers

- [x] **Take `std::string_view`** in `StringTrim*`, `SplitOnce`, `iequals`, `contains`, `ifind_first` and the other read-only string helpers, so `const char*` callers stop building temporary strings. Done for `iequals`, `ifind_first`, `SplitString`, `SplitOnce`/`SplitOnceLast`, `StringTrim` (the copying one), `ToStringUpperCase`/`ToStringLowerCase` and `JoinStrings`' `end_of_line`. `StringReplace` keeps `const std::string&` because its arguments could point into the string it changes; it now ignores an empty `old_string`, which used to loop forever.
  - Watch out: GCC lets a string literal convert to `char*` (with `-Wwrite-strings`), so `StringTrim("literal")` picks the in-place `StringTrim(char*)`. Pass a `std::string_view` or a `std::string`.
- [x] **`ci_less`** (`core/stl.h`): make it transparent (`using is_transparent = void;`) and take `std::string_view`, so map lookups don't allocate. Built on a new `wwiv::strings::icompare`.
- [x] **Replace the global `strcasecmp` / `strncasecmp` macros** (`core/strings.h:319`) with inline functions in `wwiv::strings`. Removed them instead: their 4 callers now use `icompare` and a new `istarts_with`.
- [ ] **Build hardening:**
  - [x] Add `-D_GLIBCXX_ASSERTIONS` to `linux-debug` (bounds-checks `operator[]`, `front()` and similar in libstdc++). Added in `cmake/Common.cmake` for every Debug build with GCC or Clang, not just the preset. It caught `TextFile::ReadLastLinesIntoVector` calling `back()` on an empty string for an empty file.
  - [x] Add a Linux ASan/UBSan preset. These would have caught the `strrev` and signed-`char` bugs in Phase 1. `linux-asan` (configure, build and test presets) sets the new `WWIV_SANITIZERS` cache option to `address;undefined`. Its first run failed 44 tests, now fixed:
    - `WFindFile` (Unix and OS/2) never freed the `scandir` results.
    - `TestIO` leaked its I/O objects whenever no `Application` took ownership of them.
    - Code bound references to fields of packed `vardec.h` structs, which is undefined behavior: `NetworkContact::fixup`, a `fmt::format` in `network2/post.cpp`, `VLOG` in `message_area_wwiv.cpp`, and `EXPECT_EQ` in tests. The tests copy the field with unary `+`.
    - Fixing the `-Wconversion` warning in `WFindFile` showed that `file_type_` was an `unsigned char` holding `S_IFDIR`/`S_IFREG` bits. On Linux it was always 0, so `IsDirectory()` and `IsFile()` always returned false. It is now `uint32_t`.
  - [x] Try `-Wconversion` on `core/` only (too noisy elsewhere). On for the `core` library with GCC and Clang. The library also had no `-Wall -Wextra` at all (only its tests did); it now uses `set_max_warnings` like the other targets.

## Phase 5: Error handling and API shape

- [ ] **`std::expected<T, std::error_code>` (C++23)** for `File::Open` / `Read` / `Write`, `TextFile::ReadLine` and `IniFile` values, in place of a `bool` plus a `last_error()` string.
  - [x] `File::Open` returns `std::expected<void, std::error_code>` and is `[[nodiscard]]`. `if (!f.Open(...))` still works, because `expected` tests true on success. `last_error()` is gone; the two callers log `error().message()`. `errno` is saved straight after each open attempt, since the logging and retry sleeps could change it before.
  - [x] The 31 callers that ignored the result now check it. Packet writers (`bbs/email.cpp`, `bbs/shortmsg.cpp`, `sdk/ssm.cpp`) log and stop instead of writing to a closed handle, and `bbs/external_edit_wwiv.cpp` no longer takes a failed `Read` (-1) as success. Re-opens that only came before `length()` were removed, since `length()` reads the size from the path.
  - [ ] `Read` / `Write`: callers do arithmetic and comparisons on the byte count, so returning `expected` would touch most of them. Not started.
  - [ ] `TextFile::ReadLine`: `while (f.ReadLine(&s))` can't tell end of file from an error. Not started.
  - [ ] `IniFile` values: they return the default when a value is missing or doesn't parse. Not started.
- [x] **`File` mode and share flags:** the `static const int` values combined with `|` → a scoped `enum class` with bit operators, so wrong arguments fail to compile. `File::Mode` (with `|`, `&`, `|=`) and `File::Share`; the `File::modeX` / `File::shareX` names are unchanged, so callers that combine them with `|` didn't change. Two places that stored a mode in an `int` now use `auto`.
  - [x] `File::permReadWrite` was `O_RDWR` (2, an open flag) on Unix, so `File::Remove(path, true)` did `chmod(path, 02)`, write for others only. It is now owner read and write, as on Windows and OS/2.
  - [ ] On Unix `shareDenyWrite` and `shareDenyNone` are both 0, so `File::Open` takes an exclusive `flock` for `shareDenyNone` too. Making it a shared lock would change locking between BBS instances, so it's left as is.
- [x] **`ScopeExit`:** after the Phase 1 fix, store `F` directly with no `std::function` default and no heap allocation. `std::scope_exit` is only in the Library Fundamentals TS and isn't in MSVC, so keep our own. `F` must be `std::invocable`; there's no empty guard, `swap` or move assignment any more, and `release()` cancels the call. The two callers that started empty and `swap`ped in a function (`bbs/chains.cpp`, `network2/post.cpp`) now always register one that checks a flag.
- [ ] **`Logger`:** optionally add `LOG(INFO).format("{} {}", a, b)` on top of fmt.
