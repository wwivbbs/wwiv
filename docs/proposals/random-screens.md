# Proposal: random and terminal-size variants for every display file

Status: implemented

## Problem

Today WWIV has two separate, incompatible ways to vary a screen:

- **Random**: only the logon welcome screen. `welcome.0`, `welcome.1`, ... with **no extension**, so there is no ANSI/b&w/msg choice and no width choice. Numbering must be contiguous from `.0`; a gap ends the set.
- **Width**: any file shown with `printfile()` or as a menu. `name.<N>.<ext>` (e.g. `welcome.132.ans`) is used when the user is at least N columns wide. It only applies when the plain `name.<ext>` also exists.

Because both use a bare number, `welcome.1.ans` already means "width 1 or wider", so it can't also mean "random version 1". That is why naming files `welcome.001.ans` and so on doesn't do what sysops expect.

## Proposed naming

One grammar for every display file (gfiles, menu sets, and menus):

```
<base>[.<n>][.c<cols>[x<lines>]].<ext>
```

| Part | Meaning | Examples |
|---|---|---|
| `.<n>` | random version n (any non-negative integer; gaps are fine) | `welcome.1.ans`, `welcome.2.ans` |
| `.c<cols>` | for terminals at least `cols` wide | `welcome.c132.ans` |
| `.c<cols>x<lines>` | for terminals at least `cols` wide **and** `lines` tall | `welcome.c132x50.ans` |
| `<ext>` | `.ans`, `.b&w` or `.msg`, as today, or `.six` for Sixel images (see `sixel.md`) | `logon.2.c132.six` |

The random number always comes before the size, e.g. `welcome.2.c160.ans`.

Examples for a set of logoff screens:

```
logoff.ans          logoff.1.ans          logoff.2.ans          <- under 132 columns
logoff.c132.ans     logoff.1.c132.ans                           <- 132+ columns
logoff.c160x50.ans                                              <- 160x50 or larger
```

## How a file is chosen

Same directory search order as today: the current menu set's `gfiles`, then the main `gfiles` directory. Within the first directory that has any match:

1. **Type**: same priority as today (ANSI+color: `.ans`, then `.b&w`, then `.msg`; ANSI only: `.b&w`, then `.msg`; otherwise `.msg`). For callers whose terminals draw Sixel, `.six` is tried first, before `.ans`; everyone else keeps today's order and never gets a `.six` file. A type counts as present if **any** file of that type exists for the base name, so `logoff.1.ans` + `logoff.2.ans` work without a plain `logoff.ans`.
2. **Size**: among files of that type, pick the size class that fits the user's `screen_width()` x `screen_lines()` with the largest width, then the largest height. "No size" counts as 0x0 and always fits. If no class fits (e.g. only `.c132` files and an 80-column user), use the smallest one available rather than showing nothing.
3. **Random**: pick uniformly among the files in that class. The file with no `.<n>` is version 0 of the pool, so `logoff.ans`, `logoff.1.ans` and `logoff.2.ans` are three equally likely choices.

Size is picked before random, so a wide-terminal user only ever sees art that fits, and each size can have its own number of versions.

Size and random only look at files of the chosen type, so each type has its own pool and version numbers don't have to match between types. With `logon.1.six`, `logon.2.six`, `logon.ans` and `logon.2.ans`, a Sixel caller gets one of the two `.six` files, and any other ANSI caller gets `logon.ans` or `logon.2.ans`. A Sixel caller with no `.six` file for that name gets the `.ans`, as today.

An explicit name with an extension (`printfile("foo.ans")`) is still shown as-is, with no variant lookup.

## Where it applies

Everything that goes through `CreateFullPathToPrint` in `common/printfile.cpp`: `printfile()`, menu-set menus (`bbs/menus/mainmenu.cpp`), help files, and so on. Every screen gets random and size variants with no per-screen code. The welcome screen becomes a normal `printfile("welcome")`; `Output::printfile_random` stays only as the fallback for old extensionless `welcome.N` files (see Compatibility).

## Compatibility

wwivconfig converts existing files as a new upgrade step (config revision 7, `convert_to_v7` in `wwivconfig/convert.cpp`), the same way earlier releases converted menus and gfiles:

- **Old width names**: in the main `gfiles` directory and in every menu set's directory and its `gfiles` directory, rename `<base>.<N>.<ext>` (`.ans`, `.b&w`, `.msg`) to `<base>.c<N>.<ext>`. Under the old rules every such number was a minimum width, so screens look exactly as they did before. That includes files a sysop named `welcome.001.ans` while trying to get random screens; they become `welcome.c1.ans`, and can then be renamed to `welcome.1.ans` to make them random.
- **Old random welcome names** (`welcome.0`, `welcome.1`, ... with no extension): not renamed, because WWIV can't tell whether they are ANSI or plain text. The welcome screen keeps showing them as it does today when no new-style welcome files exist, and wwivconfig logs a note suggesting `welcome.ans`, `welcome.1.ans`, ....
- If the new name already exists, or a rename fails, the file is left alone, the problem is logged, and the config stays below revision 7 so the BBS keeps reading the old name as a width. wwivconfig tries again the next time it runs. Each rename is logged.
- Before revision 7, a bare-number width file is only used when the plain file (`<base>.<ext>`) also exists, as before.
- Until a BBS has been upgraded to revision 7, the BBS keeps reading a bare number as a width. So running the new `bbs` before `wwivconfig` doesn't turn old width screens into random ones.
- WWIV's own shipped files use the new names, e.g. `gfiles/fs_msgread.c120.msg`.
- Sysops who only use plain `name.ans` see no change.

## Work

- [x] Replace `CreateFullPathToPrint` / `CreateFullPathToPrintWithCols` with one resolver (one directory scan per lookup, not one `stat` per candidate). Take the random source as a parameter so it can be tested.
- [x] Unit tests in `bbs/printfile_test.cpp` for type, size, random, mixed sets, gaps, no-fit fallback, and bare-number-as-width before revision 7.
- [ ] Unit tests for mixed `.six` and `.ans` sets for Sixel and non-Sixel callers.
- [x] Make logon use `printfile("welcome")`, keeping `printfile_random` only as the fallback for old extensionless `welcome.N` files.
- [x] `convert_to_v7` in `wwivconfig/convert.cpp`: rename old width files, log conflicts, and bump `final_wwiv_config_dat_version()` to 7. Tests in `wwivconfig/convert_test.cpp`.
- [x] Rename `install/gfiles/fs_msgread.120.msg` to `fs_msgread.c120.msg`.
- [x] Document the naming on the "Displaying Text" docs page.
