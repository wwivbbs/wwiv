# WWIV BBS TODO List

General backlog. Each file below has its open work at the top and a **Done** section at the bottom.

| File | Covers |
|---|---|
| `todo.md` (this file) | General backlog: FTN, file/message areas, infrastructure |
| `todo-claude.md` | Structural `bbs/` work: move onto `sdk/`, tests, fewer `a()` calls. Start here for `bbs/` |
| `todo-c-isms.md` | C-isms in `bbs/` and `core/` (`strtok`, `BbsAllocA`, fixed buffers, statics) |
| `todo-cpp-modernization.md` | Moving `core/` to C++23 (phased) |
| `todo-wwivd.md` | `wwivd/` robustness and cleanups (phased) |
| `todo-ci-speed.md` | CI and build speed |

Conventions: `- [ ]` is open and `- [x]` is done. When you finish an item, check it off and move it to **Done**, adding the PR number if there is one. When a whole phase or section is done, move it to `docs/done/` (same file name). The full rules are in `AGENTS.md` under "TODO files".

## Open

### Cleanups

- [ ] Make a SideMenu class so we don't need statics in the `side_menu` method.
- [ ] Redo `readmail(...)`. It's a friggin mess. (It no longer reads the mail file itself, and forwarding is a function of its own, but the rest is still one big loop.)
- [ ] Make a nightly event, or fix the check for mail forwarded to a deleted user, and then fix that.

### Email bugs

- [ ] Moving mail to a sub (`M` in `readmail`) reads the mail's text after asking "Move to which sub?", without checking that the mail is still there. If another node deleted it at that prompt, and other mail took the place of its text, someone else's private mail is posted. Read the text in the `while_open` callback of `MailList::read` after the prompt, as `mailr` does. `readmail` also reads the text it displays just after `MailList::read` closes the mail file, which leaves a much shorter gap.
- [ ] Downloading mail in a QWK packet with the option to delete it leaves the mail's attached files behind, where nobody can get at them.
- [ ] Nothing sets `status_source_verified` on incoming mail, so the mail reader shows "Source Verified" only for mail that the 4.x network software saved. That software ran `DE<method>.EXE` to check the signature of a packet with a `method`, rejected the packet if that failed, and otherwise saved `nh.method` as the type. 5.x has no such check: `read_packet` in `sdk/net/packets.cpp` just skips the signature of method 1. Check signatures first, and only then set the flag in `handle_email` (`network2/email.cpp`), since anyone can send a packet with a `method`.

### `wwivutil fix` checks to add

- [ ] Check for no conferences.
- [ ] Check for subs not part of any conference (dirs done in `wwivutil fix`).
- [ ] Sub storage type != 2.
- [ ] Free text in `msgs/email.dat` that no mail uses. Until #1908 was fixed, every mail sent to a network left its text there.

### config.json

- [ ] Make sure wwivconfig can edit wwivd and networks for the legacy 4.24 and 4.30 formats.

### MCI / pipe codes

- [ ] Add tests for `BbsMacroFilter` (also make sure it works now).
- [ ] Use `BbsMacroFilter` in `wwivutil print`.
- [ ] Expression: `|{uppercase user.name)}`

### Networking

- [ ] Figure out why the new networking stack doesn't work for mark.

### FTN

- [ ] Add an option to save packets.
- [ ] Ability to put more than 1 message per packet.
- [ ] `zone:region/node` is acceptable (not just `zone:net/node`).
- [ ] Add the ability to convert between a `FidoPackedMessage` and `FidoStoredMessage`. Then we can move dupes to a bad-message area as `FidoStoredMessage` (`.msg`).
- [ ] Update the BBS list for a network to use the FTN nodelist.
- [ ] wwivd doesn't seem to check for crash status on callout, since `wwiv::sdk::callout` never has the right file sizes for FTN, so it doesn't know if anything is waiting.

### Containers

- [ ] Create the default directory structure in containers.
- [ ] Move all binaries to `bin`, see what breaks.

### Infrastructure

- [ ] Make sure `Network.network_number` is accurate, then try to get rid of the other network numbers everywhere.
- [ ] Try to remove `a()->current_net()` and `a()->net_num()`; pass in the net as much as possible.
- [ ] Clean up wfc, since we aren't waiting for a call.
- [ ] Add tests for `UserManager` and `User` (in SDK).
- [ ] Stop using `strncpy`, `strcpy`. (Tracked in detail in `todo-c-isms.md`.)
- [ ] Finish the SDK QScan class (`sdk/qscan.h`; `UserQScan` is experimental) and move BBS qscan handling onto it.
- [ ] Move to LibSSH on all platforms. It can be built with `WWIV_SSH=libssh` (or `deucessh`, to compare DeuceSSH); next is making that the default, then removing cryptlib.
- [ ] Run the sanitizers regularly. ASan/UBSan has a preset (`linux-asan`) but doesn't run in CI; TSan has nothing yet.
- [ ] Use `Clock` more.
- [ ] Move to `datetime` as much as possible.
- [ ] Stop calling `input`; use the `input_xxx` routines instead. Make `Input1` support just a fixed set of characters (like numbers, A-Z, high ASCII too, etc).
- [ ] Clean up the context class (doc comments, treat type-0 as the email API).
- [ ] Move the `userrec` in the `User` class from the stack to the heap.
- [ ] Switch all BBS `LocalIO` subclasses to use curses `KEY_` types, not Win32 key codes, for characters > 0xff (i.e. `KEY_LEFT` not `LEFT`).
- [ ] Finish making the BBS use only the `UserManager` methods that return `optional`.

### `core::File`

- [ ] `File::lock` is unfinished on non-Windows platforms.

### Linux

- [ ] TopScreen doesn't work with `CursesIO`.

### Message areas

- [ ] Detangle the global `net_email_name` (maybe it needs to be added to `EmailData`?).
- [ ] Make the email message extend the message so most things are common between them.
- [ ] Use `read_type2_message` everywhere.
- [ ] Make `read_type2_message` use the msgapi.
- [ ] Use the msgapi more in WWIV code.
- [ ] Move posting rules shared by bbs `post()` and wwivbasic's `wwiv.msg` (`bbs/basic/next/wwiv_msg.cpp`) into `sdk/msgapi`: the anonymous rules, the may-post checks (restrictions, daily limit, networked subs), and building post text (PID line, RE:/BY:/FidoAddr with a case-insensitive "All", sanitizing text and one-line fields). Maybe find-by-serial too.

### File areas

- [ ] Clean up `char[]` usage.
- [ ] Support moving a file in the sdk (maybe `FileApi::MoveFile(old_area, new_area)`).
- [ ] Move more batch code into the batch class.
- [ ] Move `FileList` into the context (for tagged files).
- [ ] Get rid of `stripfn`.
- [ ] Move the core logic from `get_file_idz` into the sdk.
- [ ] Make `wwivutil fix` use the files API for extended descriptions.
- [ ] Add overloads of `AddFile` and `UpdateFile` that handle external descriptions too, i.e. a third parameter for the external description. Or put it into the `FileRecord` class.

## Done

- [x] The file listing, tagging, batch and upload code in `bbs/` now uses `FileRecord` instead of the raw `uploadsrec`, the first step to long filenames (#402). `bbs/filelist_test.cpp` tests what callers see. (#1949)
- [x] The sysop's mail reader and "Kill mail you sent" could show someone else's mail if another node deleted the mail at the prompt, left a file behind if it was attached at the prompt, and skipped each mail after a long wait if the mail couldn't be opened. (#1943)
- [x] Mail that came in while the user logged off could be left out of their mail waiting, so they weren't told about it at the next logon. `logoff` keeps the mail open from the count until the user is saved. (#1943)
- [x] Deleting mail in the sysop's mail reader never ended if the mail's attached file wasn't in `attach.dat`, and the reader showed the oldest mail again and again instead of ending after it. (#1943)
- [x] "Kill mail you sent" showed the user's own name as the recipient, and the wrong user number for mail to a network. (#1943)
- [x] Two nodes using the same file area lost each other's changes: `FileArea::Save` wrote back the whole `.dir` it had loaded earlier. It now applies only its own changes to what's on disk. (#1946)
- [x] `networkt` replaced a file with another one when their long names were cut to the same 8.3 name. The second one now gets a numbered name such as `FSXNET~1.ZIP`, and the long name goes in the extended description. (#1946)
- [x] QWK downloads with the option to delete mail also deleted mail that wasn't in the packet: mail that came in during the download, all of it if the user leaves mail out of packets, and multi-mail, which was never put in. (#1931)
- [x] A BBS without networks couldn't reply to local mail ("Deleted network."), and forwarded mail wasn't from its author. (#1931)
- [x] The number picked from the list of new mail at logon was ignored. (#1931)
- [x] Purging mail in the mail reader left the attached files behind. (#1931)
- [x] A form letter told the sender who the anonymous receiver of their mail is. (#1931)
- [x] `show_files` threw an exception if the directory was wider than the screen, and the mail reader never found form letters with lower case names on Linux. (#1931)
- [x] Mail with too many carbon copies for one line hung the node if the recipients were shown in it. (#1928)
- [x] A sysop couldn't attach a file from disk to mail, because the result of the copy was checked the wrong way around. (#1925)
- [x] A file that a caller uploaded was never attached to mail. (#1925)
- [x] An upload with the built-in Zmodem was lost if the caller's name for the file wasn't the one typed at the BBS. The sender could also save it outside the temp directory, by putting a path in the name. (#1925)
- [x] The list of mail to attach a file to swapped the user and system numbers of network mail. (#1925)
- [x] Multi-mail with "Show all recipients" showed only the last name on each line, without "CC:". (#1921)
- [x] Multi-mail couldn't load a mailing list, because it looked for the file without `.mml`. (#1921)
- [x] Free text in `msgs/email.dat` that no mail uses, which every mail sent to a network left there until #1908 was fixed. This is `wwivutil email pack` rather than a `wwivutil fix` check, because it rewrites the file, as `wwivutil messages pack` does. (#1912)
- [x] Modernize multi-user chat (#1933): chat lines sent as data, new commands, a history for each channel, a full-screen view (`chat_view.cpp`), and up to 100 channels with short names. `bbs/chat.cpp` is split up too: `chat.ini` settings are in `chat_config.cpp`, and finding users is in `chat_users.cpp`.
- [x] Link a chat channel to an IRC channel, with the connection in `wwivd` (PR 1919). TLS uses mbedTLS, because cryptlib can't connect to many IRC servers: it offers P-521 but refuses it from a server whose certificate has a P-256 key, and it stops at TLS 1.2. SSH still uses cryptlib. On Windows, Windows itself checks the server's certificate (`wwivd/irc_cert_win32.cpp`), because it only fetches many of the authorities it trusts when it needs them, so they aren't all in its ROOT store.
- [x] `to_number<T>` returning `std::optional<T>`: added as `parse_number<T>` (`todo-cpp-modernization.md` Phase 2). `to_number` keeps its old lenient behavior.
- [x] Removed the stale `curl`/`jq` snippet for the old `build.wwivbbs.org/jenkins` `linux-debian10` job. Release builds now run `builds/jenkins/wwiv/build{,.cmd}` from GitHub Actions (`wwiv-binaries.yml`).

## Closed questions

1. Guest user account. Is it useful? Yes, it just needs to be improved and documented.
