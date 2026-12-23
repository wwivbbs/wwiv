# Done: Modernizing `core/` to C++23

Finished phases moved from `todo-cpp-modernization.md`, newest first. Line numbers are as of commit 11adbaf.

## Phase 4: `string_view` parameters and sanitizers

- [x] **Take `std::string_view`** in the read-only string helpers, so `const char*` callers stop building temporary strings. Done for `iequals`, `ifind_first`, `SplitString`, `SplitOnce`/`SplitOnceLast`, `StringTrim` (the copying one), `ToStringUpperCase`/`ToStringLowerCase` and `JoinStrings`' `end_of_line`. `StringReplace` keeps `const std::string&` because its arguments could point into the string it changes; it now ignores an empty `old_string`, which used to loop forever.
  - Watch out: GCC lets a string literal convert to `char*` (with `-Wwrite-strings`), so `StringTrim("literal")` picks the in-place `StringTrim(char*)`. Pass a `std::string_view` or a `std::string`.
- [x] **`ci_less`** (`core/stl.h`): transparent (`using is_transparent = void;`) and takes `std::string_view`, so map lookups don't allocate. Built on a new `wwiv::strings::icompare`.
- [x] **Global `strcasecmp` / `strncasecmp` macros** (`core/strings.h:319`): removed. Their 4 callers now use `icompare` and a new `istarts_with`.
- [x] **Build hardening:**
  - [x] `-D_GLIBCXX_ASSERTIONS` (bounds-checks `operator[]`, `front()` and similar in libstdc++). Added in `cmake/Common.cmake` for every Debug build with GCC or Clang, not just the preset. It caught `TextFile::ReadLastLinesIntoVector` calling `back()` on an empty string for an empty file.
  - [x] Linux ASan/UBSan preset. `linux-asan` (configure, build and test presets) sets the new `WWIV_SANITIZERS` cache option to `address;undefined`. Its first run failed 44 tests, now fixed:
    - `WFindFile` (Unix and OS/2) never freed the `scandir` results.
    - `TestIO` leaked its I/O objects whenever no `Application` took ownership of them.
    - Code bound references to fields of packed `vardec.h` structs, which is undefined behavior: `NetworkContact::fixup`, a `fmt::format` in `network2/post.cpp`, `VLOG` in `message_area_wwiv.cpp`, and `EXPECT_EQ` in tests. The tests copy the field with unary `+`.
    - Fixing the `-Wconversion` warning in `WFindFile` showed that `file_type_` was an `unsigned char` holding `S_IFDIR`/`S_IFREG` bits. On Linux it was always 0, so `IsDirectory()` and `IsFile()` always returned false. It is now `uint32_t`.
  - [x] `-Wconversion` on `core/` only (too noisy elsewhere). On for the `core` library with GCC and Clang. The library also had no `-Wall -Wextra` at all (only its tests did); it now uses `set_max_warnings` like the other targets.

## Phase 0: Compiler minimum

- [x] **Require Visual Studio 2022 17.14 (`_MSC_VER` 1944).** It is the Visual Studio 2022 LTS release and supports the same platforms as 17.2. It brings `std::expected` with its monadic operations (17.6+), `std::print`, and the rest of the C++23 library. Updated in `core/wwivport.h`, `cmake/Common.cmake`, `builds/win/check-prereqs.ps1` and `README.md`.
