# TODO: Structural issues in `bbs/` (address before most of `todo-c-isms.md`)

These four structural issues should come before most of the C-ism list in `todo-c-isms.md`, because fixing them deletes or contains much of the code that list complains about.

Counts below are as of commit 1be735c8d. These findings are based on file counts, includes and grep, plus a check that the duplicated sdk code exists. The bbs and sdk versions of the format code have not been compared line by line.

## Next up

1. [ ] Email first: the sdk API already exists and the bbs code is messy.
   - Add characterization tests.
   - Move the code onto `sdk/msgapi`.
   - Take what each function uses as parameters instead of calling `a()` (see #3).
2. [ ] Posts: `subacc.cpp` → `WWIVMessageArea`.
3. [ ] Clean up the remaining C-isms in each file as you pass through it, rather than as a separate sweep.

## Open

### 1. `bbs/` duplicates the data layer that `sdk/` already provides

`sdk/` has proper, tested APIs for message storage and email, but much of `bbs/` still reads and writes the on-disk formats itself with `Read(&rec, sizeof(rec))`.

- [ ] **Posts:** `bbs/subacc.cpp` reads and writes the posts in the `.sub` files itself, which `sdk/msgapi/message_area_wwiv.cpp` does too.
- [ ] **Email:** these files work directly on `mailrec`, alongside `sdk/msgapi/email_wwiv.cpp`:
  - `misccmd.cpp`, `sysopf.cpp`, and the cleanup at logoff in `lilo.cpp`
  - `email.cpp` (only `delmail`, until its callers in `misccmd.cpp` and `sysopf.cpp` use `WWIVEmail::DeleteMessage`)

**Why first:** two implementations of the same file format can drift apart and corrupt data. Moving `bbs/` onto the sdk APIs deletes several P1/P2 items in `todo-c-isms.md` instead of fixing them one by one: the `subacc.cpp` buffers, and the `multmail.cpp` buffers.

### 2. Thin test coverage in `bbs/`

- [ ] Add characterization tests around each module before refactoring it. `readmail`, `multmail`, `attach` and `vote` have them, on the shared `email_fixture.h`.

`bbs/` has 21 test files for about 95 source files, compared with 40 in `sdk/` and 26 in `core/`. The code most in need of change is the least tested: `email`, `msgbase1`, `listplus` and `netsup`. `todo.md` already says "redo readmail(...) It's a friggin mess." Tests are what make #1 and the C-ism rewrites safe.

### 3. Global service locator: `a()`, `bout`, `bin`

- [ ] Adopt a rule: only top-level code calls `a()`, and new and refactored functions below it take what they use (`Config`, `User`, `Network`, and an output/input interface) as parameters. (The rule is in `AGENTS.md`; this stays open until most of `bbs/` follows it.)

104 of the 115 `.cpp` files in `bbs/` call `a()`. In total there are about 3,800 `a()->` and 4,500 `bout.`/`bin.` uses. That hidden coupling is the main reason `bbs/` is hard to test (#2).

The rule used to be to pass `Context&`. That suits `fsed`, which also runs outside the BBS, but `Context` offers only about half of what `bbs/` uses `a()` for, and adding the rest would make it a second `Application`. Functions that already take `Context&` can stay that way. The BBS runs one process per caller, which scales well enough, so the reasons to pass things in are clarity and testing, not threads. Don't do a big-bang rewrite; with the rule above, coverage improves file by file.

### 4. File layout left over from DOS overlays

- [ ] When a module is touched for #1 or #3, move it into a feature-named unit (as `menus/` and `qwk/` already are). Don't reorganize this on its own.
- [ ] Confine raw `Read(&x, sizeof x)` of the packed on-disk structs in `sdk/vardec.h` to sdk serialization code. Doing #1 achieves this for `bbs/`.

`bbs/` is mostly free functions (343 declared in its headers), grouped into files like `bbsovl1/2/3`, `bbsutl/1/2` and `xferovl/xferovl1`. Those names come from DOS overlay segments, not from features, so related logic is scattered and file names don't tell you where anything lives.

## Done

### 1. `bbs/` duplicates the data layer that `sdk/` already provides

- [x] **Message text storage:** `message_file.cpp` uses `Type2Text`, so its static `gat` is gone. `Type2Text` no longer adds sections to the file to look for text that isn't there, which made the file 2 TB long for text that couldn't be saved (a `stored_as` of 0xffffffff). `delete_message` tells the other nodes that the posts changed itself, because `remove_link` only does when there was text to free. (#1944)
- [x] `readmail.cpp` and `qwk_email.cpp` use `WWIVEmail` through a new `MailList`, which finds mail again when another node moved it. (#1931)
- [x] Sending mail in `email.cpp` adds the record through `WWIVEmail::AddRecord`, and builds the list of carbon copies before it saves the text, so `lineadd` is gone. `OpenEmailApi` tries all of `WWIVEmail`'s opens again when another node has the mail open, because waiting only for the first one lost mail. Carbon copies no longer reveal an anonymous recipient, and anonymous mail can't be copied to a network, because packets always name the sender. (#1928)
- [x] `attach.cpp` uses `WWIVEmail`, and the new `sdk/msgapi/email_attachments.h` for `attach.dat`. `misccmd.cpp` and `sysopf.cpp` still read `attach.dat` directly. (#1925)
- [x] `multmail.cpp` sends through `WWIVEmail::AddMultiMail` instead of writing `mailrec` itself. (#1921)
- [x] **Votes:** `sdk/votes.h` has the API for `voting.dat`. `vote.cpp`, `voteedit.cpp`, the check for new questions in `lilo.cpp`, and deleting a user in `usermanager.cpp` use it, so nothing outside of it reads `votingrec`. This uncovered that the BBS never saved the number of votes for each answer, because it opened the file read-only, so `wwivutil votes recount` restores the totals from the user records. (#1923)

### Other

- [x] Fix the four P0 overflows from `todo-c-isms.md` (`xferovl.cpp`, `dropfile.cpp`, `message_file.cpp`, `netsup.cpp`). These came first regardless of the structural work, since they were small and `netsup.cpp` was reachable from remote network input.
