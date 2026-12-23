# Build speed: remaining work

Follow-ups to the build-speed work. Open items last checked against the
workflows on 2026-12-16.

## Open (in order of payoff)

- [ ] Reduce header fan-out. A change to `sdk/chains.h` (#1811) pushed the PR
  builds to 249s (Windows) and 169s (Linux), because widely included headers
  like `common/context.h` include `sdk/config.h`. `core/strings.h` is
  included by most `.cpp` files and `bbs/bbs.h` by ~120. #1876 changed
  `core/file.h` and rebuilt nearly everything: build step 568s (Windows) and
  351s (Linux), vs 48s/27s for a small change the day before. Now the
  biggest remaining cost in CI.
- [ ] **Release workflow: ccache instead of sccache for Windows**
  (`wwiv-binaries.yml`, matrix `compiler_cache: sccache`). Same change as
  #1817; the release build runs `build.cmd`, and `BuildSpeed.cmake` now
  prefers ccache. Its cache (`sccache-release-win-x86`, ~526 MB) can go after.
- [ ] **Windows linking and configure.** Linking is ~30s of the build step
  (`binkp_tests.exe` alone ~10s). Try `lld-link` (LLVM is on the runners) or
  `/DEBUG:FASTLINK` / `/INCREMENTAL:NO` for the debug test executables.
  Configure (48s on #1877) now takes as long as a warm build.
- [ ] `lukka/run-vcpkg` in `wwiv-binaries.yml` ("Setup a new vcpkg") looks
  unused, since the build uses the submodule vcpkg. Check that nothing relies
  on the `VCPKG_ROOT` it sets or its bootstrap, then remove it.
- [ ] Drop the "Fetch vcpkg baseline commit" step now that the baseline
  matches the submodule (or keep it as a cheap guard).
- [ ] Precompiled headers (`target_precompile_headers`) for `bbs_lib` and
  the test targets (gtest, fmt, `<filesystem>`, `core/strings.h`). Helps
  cache misses (release `bbs_lib` at -O2 is the slow part) and local builds.
  Note PCH and ccache need `sloppiness=pch_defines,time_macros`; measure.
- [ ] Consider `gtest_discover_tests(... DISCOVERY_MODE PRE_TEST)` so test
  discovery doesn't run every test binary at build time.

**Known caveat:** `check_linker_flag` caches its result, so uninstalling
mold/lld after configuring breaks links until the cache var is cleared.

## Timings

| Job | Before (2026-11-21) | 2026-11-28 | 2026-11-29 | Now (2026-12-15, #1877) |
|---|---|---|---|---|
| PR linux-debug | ~6 min | 2.3 min (build 63s, test 39s) | build 22s, test 14s | 1.3 min (configure 5s, build 27s, test 14s) |
| PR windows-x86-debug | ~9.5 min | 4.9 min (build 137s, test 72s, configure 34s) | cold ccache run (623s); 19s in-job rebuild | 3.0 min (configure 48s, build 48s, test 22s) |
| Release ubuntu-26.04 | 15-22 min (self-hosted) | 5.2 min (build ~3.2 min, 80% hits; test 44s; cpack 20s) | not re-measured | not re-measured |
| Release windows-2022 | — | 8.7 min (build ~6.3 min, 82% hits) | not re-measured; still sccache | not re-measured; still sccache |

The 111 misses in each release build on 2026-11-28 came from real source
changes (several merges in a row), not from cache-busting.

## Done

- [x] Measured the warm Windows PR build on main (after #1817's cold run
  saved the cache): #1877 took 3.0 min, with a 48s build step. See Timings.
- [x] #1727 `ci-build-speed`: compiler cache (ccache/sccache) and vcpkg binary
  cache in the PR build, fetch only the vcpkg baseline commit instead of
  unshallowing, CMake auto-detection of ccache/sccache and mold/lld
  (`cmake/BuildSpeed.cmake`).
- [x] #1749/#1750: release builds (`wwiv-binaries.yml`) get their own compiler
  cache (`release-<distro>` key), written only by main.
- [x] #1754: release builds get their own vcpkg binary cache.
- [x] Release jobs moved off the self-hosted debian-11/12 runners onto
  GitHub-hosted `ubuntu-26.04` and `windows-2022`, and install `mold`. So the
  "install ccache/mold on the self-hosted runners" items no longer apply.
- [x] All third-party actions are pinned to commit SHAs, and `zizmor.yml` audits
  the workflows.
- [x] `builtin-baseline` in `vcpkg.json` now matches the vcpkg submodule
  (`93ad765c7b`), so the "Fetch vcpkg baseline commit" step is a no-op.
- [x] The version string only reaches `core/version.cpp` (via
  `version_internal.h`), so a new build number doesn't invalidate the cache.
- [x] #1810: ctest runs in parallel. `test-base` sets `"execution": {"jobs": 8}`
  (2x the 4 vCPUs on GitHub runners; the tests are process-startup bound),
  and the release scripts pass `-j8`. Fixed `ImportDir` in
  `wwivbasic/embedding_test.cpp` (named its temp dir after `this`, which can
  repeat across processes). CI test step: Windows 72s -> 20s, Linux 39s -> 12s.
- [x] #1813: cryptlib builds with `make -j<cores>` and through ccache (masquerade
  mode: a dir of compiler-named symlinks to ccache, first in `PATH`, because
  cryptlib's makefile takes `CC` as one word and picks clang/gcc/cc itself).
  cryptlib is on the Linux build's critical path: every target that links it
  waits for `libcl.a`. Measured in one CI job: serial 51s, `-j4` 22s, `-j4` +
  warm ccache 7s. Linux build step 42-44s -> 22s.
  - cryptlib passes a new random `-DFIXED_SEED` to every compile, so ccache's
    direct mode always misses; preprocessor mode still hits (only
    `random/random.c` uses the seed). That's why a warm build is 7s, not 1-2s.
- [x] #1817: the Windows PR build uses ccache instead of sccache, and
  `BuildSpeed.cmake` prefers ccache with MSVC too. sccache runs the MSVC
  preprocessor on every hit (~600 hits took ~85s even at 99.8% hits from
  local disk); ccache's direct mode skips it. A clean warm rebuild in CI took
  19s (604/605 direct hits) vs ~120s for the sccache build step. The first
  ccache build on main was cold (623s) and saved the cache on 2026-11-29.
