# Proposal: Sixel graphics in display files and menus

Status: draft

Issue: #1836

## Problem

Sysops want to show real images (logos, photos, art) to callers whose terminals can draw them, from any menu, while callers on ordinary ANSI terminals keep seeing the existing `.ans` / `.b&w` / `.msg` screens.

SyncTERM, xterm (`-ti vt340`), mlterm, foot, WezTerm, Windows Terminal and others support **Sixel**, a DEC format that sends a bitmap as printable ASCII inside a DCS escape sequence:

```
ESC P q                     <- DCS start; 'q' = sixel
"1;1;320;200                <- raster attributes (aspect, width, height)
#0;2;0;0;0 #1;2;100;50;0    <- color registers (RGB, percent)
#1~~~~@@@@!20~-             <- pixel data: each char in ? .. ~ is a 1x6 column
ESC \                       <- ST (end)
```

It is 7-bit, so it passes through telnet and SSH unchanged and never contains IAC (0xFF). Sysops make `.six` files with `img2sixel` (libsixel) or `magick in.png sixel:out.six`.

Synchronet's add-ons (e.g. SixelGallery) already show Sixel images to SyncTERM callers, gated on the CTerm version (`cterm_version >= 1189`).

## Why `printfile` can't show it today

`Output::printfile_path` in `common/printfile.cpp` would corrupt a Sixel file:

1. It enables MCI and sends each line through `outstr()`. Sixel data uses every character from `?` to `~`, including `|`, `{`, `}` and `@`, so `|` followed by digits is taken as a WWIV color code.
2. It reads the file as lines and adds `nl()` after each, inserting CR/LF into the image, and counts lines for pausing.
3. It echoes to the local console, which can't draw Sixel and would show pages of noise.
4. Its Ctrl-Z/SAUCE handling is meant for ANSI art.

So Sixel needs a detection step, a raw output path, and a place in the display-file lookup.

## Detecting support

At logon, in `check_ansi()` (`bbs/bbsutl.cpp`), next to the existing cursor-position probe:

- Send **DA1** (`ESC [ c`) immediately followed by the existing **DSR** (`ESC [ 6 n`). Terminals answer in order, so when the DSR reply (`ESC [ row ; col R`) arrives we know any DA1 reply has already arrived. Terminals that ignore DA1 therefore cost no extra timeout.
- Parse the DA1 reply `ESC [ ? Ps ; Ps ; ... c`. **Attribute `4` means Sixel.**
- SyncTERM doesn't send a standard DA1 reply. It answers with its CTerm identification instead: `ESC [ = 67;84;101;114;109;1;326 c` ("CTerm" in ASCII, then version 1.326), with no `ESC [ ?` form and so no attribute `4` (tested against SyncTERM, CTerm 1.326). Parse that form as well, compute the version as major * 1000 + minor, and treat 1189 or later as Sixel-capable, matching Synchronet.
- Optionally ask for the character cell size in pixels (`CSI 16 t`, reply `CSI 6 ; h ; w t`) so later work can pick an image that fits.

The result is stored on the session (`SessionContext`) as a `TerminalCaps`-style struct (`sixel`, `cell_width_px`, `cell_height_px`). It belongs to the connection, not the user, because the same user may call from different clients. The probe code goes in `common/` next to `screen_position()` in `RemoteSocketIO` / `RemotePipeIO`, with the reply parser as a free function so it can be unit tested without a socket.

A per-user setting overrides detection: **Auto** (default), **On**, **Off**. "Off" is for callers on slow links or terminals that claim Sixel but draw it badly; "On" is for terminals that draw it but don't report it. Callers change it from the defaults menu next to the ANSI/color settings.

## Showing an image

Add `Output::print_sixel(const std::filesystem::path&)`:

- Read the file as bytes and find the first Sixel DCS: `ESC P`, optional numeric parameters (digits and `;`), then `q`. Any other DCS (font loading, for example) doesn't count. Send that DCS through its closing `ESC \` straight to `remoteIO()->write()`, with no MCI, no added newlines and no pause counting.
- Validate the payload between the `q` and the `ESC \`: only printable bytes 0x20-0x7E plus CR and LF are allowed, which covers all Sixel data and control characters. If there's no Sixel DCS, no closing `ESC \`, or any other byte (including `ESC` or other C0 controls) inside it, send nothing, log the file name at `LOG(WARNING)`, and return `false`. With that check, stray bytes (SAUCE records, editor junk) and other escape sequences never reach the caller.
- Honor `file_bps` throttling the same way `printfile_path` does.
- On the local console, show a one-line placeholder such as `[image: logo.six 320x200]` instead of the data.
- Afterwards, `nl()` and `clear_lines_listed()` so the next screen doesn't pause early. When Sixel scrolling is on (DECSDM reset, xterm's default), the terminal leaves the cursor below the image, so text that follows starts there. When DECSDM is set, the image is drawn from the top-left corner and the cursor doesn't move, so later text can overlap the image. This first version doesn't handle that case (see Open questions).
- If the caller doesn't support Sixel, do nothing and return `false`, so callers can fall back.

## Where images come from

**Display files.** `.six` becomes a display-file type. In `CreateFullPathToPrint` (or the single resolver from the random-screens proposal), when the session supports Sixel, `.six` is tried before `.ans`:

| Caller | Type order |
|---|---|
| Sixel + ANSI + color | `.six`, `.ans`, `.b&w`, `.msg` |
| ANSI + color | `.ans`, `.b&w`, `.msg` (unchanged) |
| ANSI | `.b&w`, `.msg` (unchanged) |
| none | `.msg` (unchanged) |

`printfile_path()` dispatches on the chosen file's extension: `.six` goes to `print_sixel`, and everything else goes through the text path as today. The check goes in `printfile_path()` rather than `printfile()` because several callers resolve a path and call `printfile_path()` directly: menu headers in `Menu::DisplayMenu` (`bbs/menus/mainmenu.cpp`), `bbs/gfiles.cpp` and `bbs/menus/menusupp.cpp`. Putting it there means a `.six` file never goes through the MCI/text path, whichever function picked it. If `print_sixel` rejects the file, `printfile_path()` resolves the name again without `.six` and shows the `.ans` (or whatever comes next), so a bad image never leaves the caller with nothing. So any existing screen (`logon`, `welcome`, `logoff`, menu headers, help files) can get an image version by adding `name.six` next to `name.ans`, with no menu changes. Callers without Sixel never see the `.six` file.

It follows the naming in `random-screens.md`: `welcome.1.six`, `welcome.2.six` are random versions, and `logo.c132.six` is for 132+ column terminals. A sysop can make a wide-terminal image the same way they make wide ANSI art. The type is picked first, so size and random only choose among `.six` files for a Sixel caller and among `.ans` files for everyone else. Version numbers don't have to match between the two: `logon.1.six` and `logon.2.six` can sit next to a single `logon.ans`.

**Menus ("from any menu").** The existing `PrintFile` / `PrintFileNA` menu commands go through `printfile()`, so `PrintFile logo` already picks `logo.six` for Sixel callers and `logo.ans` for everyone else. One new command is added for images that have no text fallback:

```
ShowImage <filename>

  Shows a Sixel image (.six) to callers whose terminals support it.
  Does nothing for other callers.
```

**Scripts.** Expose `print_sixel` and the `sixel` capability to WWIVbasic in `bbs/basic/next/`, so scripts can build galleries or pick images themselves.

**Pipe code.** A pipe code that shows an image would let `.ans` files and menu prompts include one inline. It's left out of the first version (see Open questions) because the pipe-code path is the one that would mangle the data.

## Not in the first version

- **Converting PNG/JPEG when shown.** WWIV could use libsixel to convert and scale images to fit each caller's terminal. That adds a C dependency to the Windows x86 and OS/2 builds, and `img2sixel` run by the sysop covers most uses. Revisit once size detection is in.
- **Uploading or viewing user-supplied images** (file areas, messages). Those are untrusted input and need sanitizing beyond trimming to the DCS.
- **Other image protocols** (kitty, iTerm2, SyncTERM's JPEG XL/PPM). The same `TerminalCaps` struct and display-type order can take them later.

## Things to watch

- **Size and speed**: a full-color image is often 50-500 KB. That is fine over telnet/SSH, but slow with `file_bps` throttling or emulated baud rates. The sysop docs should recommend small palettes and modest sizes.
- **Scrolling**: whether a tall image scrolls the screen depends on Sixel Display Mode (DECSDM, private mode 80), whose default differs across terminals. Images taller than the screen should be avoided. WWIV shouldn't change DECSDM itself until we've tested its effect on SyncTERM and xterm.
- **Width**: a 640-pixel-wide image is about 80 columns with an 8-pixel font. Wider images are clipped or wrapped differently by each terminal, which is what `.c<cols>` variants are for.
- **Windows build**: nothing here is platform-specific, but keep byte counts in `size_t`/`int64_t` cleanly for 32-bit x86.

## Open questions

- Confirm against `src/conio/cterm.adoc` that CTerm 1.189 is still the right minimum for Sixel, and whether SyncTERM draws Sixel while its RIP mode is on (RIP and Sixel callers will often be the same people).
- Where should the per-user Auto/On/Off setting live? `vardec.h` user records can't change layout, so it needs a spare field or a separate store.
- Should there be a pipe code for inline images, and if so, how should `print_sixel` be reached from inside `outstr()` without MCI touching the data?
- When DECSDM is set, how should we keep text from overlapping the image? Options: send `CSI ? 80 l` before each image so the terminal scrolls and places the cursor itself, or move the cursor ourselves using the image height from the Sixel raster attributes (`"Pan;Pad;Ph;Pv`) divided by the detected cell height. Decide after testing SyncTERM and xterm.
- Should the sysop console show anything better than a placeholder (e.g. render to a Windows/X11 window)? Probably not.

## Work

- [ ] DA1 reply parser and CTerm version parser as free functions in `common/`, with unit tests for xterm, mlterm, Windows Terminal, SyncTERM (`ESC[=67;84;101;114;109;1;326c`) and no-reply cases.
- [ ] Send DA1 with the existing DSR probe at logon; store the result on `SessionContext`. Log the detected capabilities at `VLOG(1)`.
- [ ] Per-user Auto/On/Off setting and a defaults menu entry.
- [ ] `Output::print_sixel` with Sixel DCS selection and payload validation, `file_bps` throttling and a local-console placeholder. Tests using a fake remote IO that check the bytes sent are exactly the Sixel DCS, that a leading non-Sixel DCS is skipped, and that unterminated strings or ones containing `ESC`/C0 bytes send nothing and return `false`.
- [ ] `.six` as a display type in `CreateFullPathToPrint`, first in the order only when Sixel is enabled; `printfile_path()` dispatches on the extension and falls back to the next type if `print_sixel` rejects the file. Tests that a menu header (`Menu::DisplayMenu`) picks up a `.six` file. Tests in `bbs/printfile_test.cpp`, including mixed `.six` and `.ans` sets: a Sixel caller gets a random pick from the `.six` files, other callers from the `.ans` files, and a Sixel caller with no `.six` gets the `.ans`.
- [ ] `ShowImage` menu command in `bbs/menus/menucommands.cpp`.
- [ ] WWIVbasic binding for `print_sixel` and the capability flag.
- [ ] Ship a sample `install/gfiles/logon.six` (or a small WWIV logo) so sysops can try it.
- [ ] "Displaying Text" docs: `.six` files, how to make them with `img2sixel`/ImageMagick, size advice, and the user setting.
