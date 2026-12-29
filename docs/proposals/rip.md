# Proposal: RIPscrip graphics

Status: draft

## Problem

Sysops have asked for RIP (RIPscrip) graphics again. WWIV 4.24 supported it through RIPspeed, an add-on by Zachary G. Ives licensed for 4.24. That code was DOS-only (Borland C, `findfirst`, `peekb`, a RIPdrive TSR for the local console). It was dropped in 4.30, so this is a reimplementation, not a port. RIPspeed's design is used only as a reference for what sysops and callers expect.

SyncTERM is the client most callers would use today. It has a per-BBS RIP setting: none, v1 (needs EGA mode) or v3 (any screen mode).

## Which version

| Version | Spec |
|---|---|
| 1.54 (July 1993) | Complete: `ripsc154.zip` on breakintochat.com |
| 2.0 Alpha 4 (Dec 1994) | Draft only: `ripsc200.zip` |
| 3.0 (1996) | No spec, only a white paper. SyncTERM's v3 mode was built from the 2.0 draft and the RIPterm help file. |

**Target 1.54.** Almost all surviving RIP art and editors are 1.5x, and SyncTERM draws 1.54 files in both of its modes. WWIV only passes RIP files through to the terminal, so it doesn't need to understand 2.0 or 3.0 commands. A sysop can still send a 2.0/3.0 file to callers whose terminal reports that version.

## What 4.24 did, and what happens to each part

| 4.24 (RIPspeed) | This proposal |
|---|---|
| `rip_check()`: send `ESC[!`, read `RIPSCRIP015400`, keep the version in `rip_ver` | Same probe, joined with the existing DSR probe (see Detection) |
| `sysstatus_disable_rip` user flag, "RIP" toggle in defaults | Per-user Auto/On/Off setting, shared with Sixel |
| `printmenu(N)` shows `MENUn.MNx` from one of 6 RIP menu sets | Menus and gfiles get a `.rip` variant through the normal display-file lookup |
| RIP menu sets stored on the caller's PC, checked with `\|1F` and sent with Zmodem block transfer (`\|9`) | Not in the first version. SyncTERM supports both, so it can be added later (see below) |
| `HELLO`/`GOODBYE`/`NEWUSER`/`WELCOME.RIP` | Plain `.rip` versions of existing screens (`logon.rip`, `logoff.rip`, ...) |
| `FSED.RIP`/`WWIVEDIT.RIP` editor button bars | Second phase (needs the text-window work below) |
| `yn()`/`ny()`/`ynq()` RIP pop-ups (menus 330, 331, 335) | Second phase: optional `yn.rip` / `ynq.rip` |
| `rip_cls()` = `!\|*`, `$SAVEALL$`/`$RESTOREALL$` around help and doors | `cls()` resets the RIP scene when one is showing; save/restore around doors |
| Hard-coded RIP chain/gfile/qscan/timebank pick lists | Dropped; sysops draw these as menu `.rip` files |
| `^P^P<ch>` substitution codes inside RIP files (`interpret()`) | Open question; not in the first version |
| `door<N>.rip` shown before a chain runs | Dropped; a chain's menu entry can `PrintFile` it |
| `ansir_rip_only` chain flag | `rip_only` on `chain_t` |
| Drop file line with RIP Y/N | `door32.sys` emulation `3` for RIP callers |
| RIPdrive local console rendering | Dropped; local console shows a placeholder |
| Hypertext (`^E`) and submenu macros | Dropped |

The 4.24 bit values can't be reused: `sysstatus_rip` (0x8000) is now `sysstatus_menusys`, `sysstatus_disable_rip` (0x80000) is now `sysstatus_msg_priority`, and `ansir_rip_only` (0x80) is now `ansir_binary`.

## Detection

At logon, in `check_ansi()` (`bbs/bbsutl.cpp`), send `ESC [ !` together with the DSR probe (`ESC [ 6 n`), and with DA1 if the Sixel proposal is done first. Terminals answer in the order the queries were sent, so once the DSR reply arrives, a RIP reply would already have come.

A RIP terminal answers with plain text, **not** an escape sequence: `RIPSCRIP` then six digits. 4.24 read them as major (2), minor (2), vendor (1), revision (1), so 1.54 is `RIPSCRIP015400`. SyncTERM sends `RIPSCRIP015410` in v1 mode and `RIPSCRIP030001` in v3 mode, and nothing when RIP is off (`ripper.c`: the reply comes from inside the RIP parser). Tested against SyncTERM in v3 mode: `ESC[!` followed by `ESC[6n` came back as `RIPSCRIP030001\x1b[3;1R`, so the RIP reply does arrive first and the DSR still answers. `RemoteSocketIO::screen_position()` and `RemotePipeIO::screen_position()` currently throw away everything before the `ESC` of the DSR reply. They need to keep those bytes and hand them to a parser.

- Reply parser: a free function in `common/` (e.g. `parse_rip_version(std::string_view) -> std::optional<int>`), unit tested without a socket.
- The result (`rip_version`, 0 = none) goes in the per-connection `TerminalCaps` struct on `SessionContext` that the Sixel proposal adds. It describes the connection, not the user.
- Per-user **Auto** (default) / **On** / **Off**, in the defaults menu next to ANSI and color. "On" without detection is for terminals that draw RIP but don't answer `ESC[!`. Store it in the same spare `userrec` byte as the Sixel setting (e.g. two bits each in `res_byte`), so both don't each need a new field.
- `rip_on()` = detected (or forced On) and not Off, and ANSI is on.
- **Never send `ESC[1!`** (RIP off) on the caller's behalf. In SyncTERM it turns RIP off until the caller reconnects; `ESC[2!` can't turn it back on. If a user switches RIP off mid-session, WWIV just stops sending `.rip` files.
- After `ESC[1!`, or if the terminal's mouse mode is left on, SyncTERM reports clicks as xterm mouse sequences (`ESC [ M` + 3 bytes). The input layer should recognize and drop these, so a click outside a RIP button doesn't turn into junk keystrokes.

## Showing a RIP file

`.rip` becomes a display-file type. With RIP on, it is tried first:

| Caller | Type order |
|---|---|
| RIP | `.rip`, then the normal order (`.six` if supported, `.ans`, `.b&w`, `.msg`) |
| everyone else | unchanged |

`printfile()` sends a `.rip` to `Output::print_rip(path)`. It must not use the normal `printfile_path` line loop:

- **No MCI**: every RIP command is `|`-delimited (`!|c0F|Y04000300|@0F00Y`). WWIV pipe colors would corrupt it.
- **No pause counting and no word wrap**: RIP lines can be long, and a pause prompt inside a scene breaks the drawing.
- **Line endings**: always send CR LF, whatever the file uses. RIP ends a command only on CR and ignores LF, so in a file with LF-only endings each line runs on into the next. Tested: with the 4.24 `FEDIT.RIP`, whose CRs had been stripped by git, a button at the end of a line sent its command plus the `!` of the next line (`\r/TI\r!` instead of `\r/TI\r`). Keep `\` line continuations. Each `!|` command must start at column 0.
- **`file_bps` throttling** works as in `printfile_path`.
- **Local console**: show `[RIP: logon.rip]` instead of the data.
- Afterwards, call `clear_lines_listed()`.

It follows the naming in `random-screens.md`, so `logon.1.rip` and `logon.2.rip` are random versions. Size variants (`.c132`) don't apply, because RIP 1.54 is always 640x350.

Menus need no new command: menu sets already show their screens through `printfile()`, so adding `main.rip` next to `main.ans` works. Mouse buttons in a RIP menu send their host command as keystrokes, so the existing hotkeys handle them. Tested in SyncTERM v3 mode with the 4.24 `FEDIT.RIP`: each button sent its host command, with `^M` as CR and `^Y`/`^W` as control characters, and the `((Color::0,1,...,9))` pop-up list sent `^P` followed by the picked digit.

## Screen state

A RIP scene usually sets a text window (`|w`) and draws buttons around it. WWIV has to undo that when it moves on:

- Track a `rip_scene_active` flag on the session. `print_rip` sets it.
- `Output::cls()`: when the flag is set, send `!|*` (RIP reset: clears graphics, mouse fields and text window) before the ANSI clear, then clear the flag. This matches 4.24's `rip_cls()`.
- Before running a door, if a scene is active, send `!|1\x1b0000$SAVEALL$`, and `$RESTOREALL$` afterwards, as 4.24 did. Doors that write ANSI then don't draw over the buttons.
- **Text window size**: if a scene sets a smaller text window, `screen_lines()` is wrong and pausing breaks. First version: document that RIP menus should leave the text window at least 80x25 at the bottom of the screen, or end with a pause. Second phase: query the window, as 4.24's `setmsgview()` did. SyncTERM answers `RIP_QUERY` (`!|1<ESC>0000$TWY0$`) for `$TWX0$`, `$TWY0$`, `$TWX1$`, `$TWY1$`, `$TWW$`, `$TWH$` and `$TWFONT$` (from its source; not yet tested against a live session).

## Chains and doors

- Add `bool rip_only` to `chain_t` (`sdk/chains.h`) with a cereal version bump. Hide those chains from non-RIP callers, as with `local_only`. Edit it in wwivconfig and the BBS chain editor.
- `GetDoor32Emulation()` (`bbs/dropfile.cpp`) returns `3` when `rip_on()`.

## Not in the first version

- **RIP menu sets stored on the caller's PC.** SyncTERM supports what this needs (from its source; not yet tested live): `|1F` file query modes 00-04 against a per-BBS RIP cache directory, and `|9<ESC>` block mode downloads into that directory with Xmodem, Ymodem or Zmodem. It also needs a menu-set download flow and a way to tell when the cached copy is out of date. Revisit if large RIP menus turn out to be slow over telnet.
- **Substitution inside RIP files** (user name, time left, and so on). 4.24 used `^P^P<ch>`. A new version would need syntax that can't collide with RIP's `|`, `$...$` text variables or MegaNums.
- **Pop-up yes/no prompts and editor button bars**: they need the text-window query.
- **RIP 2.0/3.0 commands and icons**: passed through but not checked.
- **Local console rendering.**

## Open questions

- Does a plain ANSI terminal show anything for `ESC[!`? `!` is an intermediate byte, so a strict VT parser waits for a final byte. The `ESC` of the DSR probe that follows should cancel it. Test with xterm, Windows Terminal, NetRunner and PuTTY before turning the probe on by default. If any of them misbehave, send it only when the user setting is Auto and the client looks like SyncTERM.
- Does a RIP v1 screen drawn by SyncTERM in v1 (EGA) mode look the same as in v3 mode? Sysops will make art for one mode and callers will use either.
- Sample art: RIPspeed's `RIPMENUS.ZIP` and the 4.24 `.RIP` screens were licensed to WWIV for 4.24, and it's unclear whether WWIV can still ship them. Plan to draw new samples (e.g. with RIPaint under DOSBox) unless that can be confirmed.

## Work

- [ ] `parse_rip_version()` in `common/` with tests: `RIPSCRIP015400`, `RIPSCRIP015410` (SyncTERM v1), `RIPSCRIP030001` (SyncTERM v3), garbage, and a RIP reply followed by a DSR reply in one buffer.
- [ ] Keep the bytes before the DSR `ESC` in `RemoteSocketIO`/`RemotePipeIO::screen_position()`; send `ESC[!` in `check_ansi()`; store the version in `TerminalCaps`. Log it at `VLOG(1)`.
- [ ] Per-user Auto/On/Off setting (shared byte with Sixel) and a defaults menu entry; `rip_on()`.
- [ ] `Output::print_rip()` with raw output, CR LF line endings, `file_bps`, local placeholder, `rip_scene_active`. Tests with a fake remote IO checking the exact bytes sent (no MCI, `!|` at column 0, LF-only input sent as CR LF).
- [ ] Drop `ESC [ M` mouse reports in the input layer.
- [ ] `.rip` in the display-file resolver, first only when `rip_on()`. Tests in `bbs/printfile_test.cpp`.
- [ ] `cls()` sends `!|*` when a scene is active; `$SAVEALL$`/`$RESTOREALL$` around doors.
- [ ] `chain_t::rip_only` (cereal version bump, wwivconfig and BBS chain editors); door32 emulation 3.
- [ ] Sample `logon.rip` / `logoff.rip` in `install/gfiles`.
- [ ] "Displaying Text" docs: `.rip` files, how to make them, text-window advice, the user setting, SyncTERM setup (RIP v1 needs EGA mode).
