# Done: C-isms in `core/` and `bbs/`

Finished sections moved from `todo-c-isms.md`, newest first.

## P0: Memory-safety bugs

- [x] **`bbs/message_file.cpp` `readfile`:** `out.size() - MSG_BLOCK_SIZE` wrapped around for messages shorter than one block, so their trailing `^Z` was never stripped. `sdk/msgapi/type2_text.cpp` had the same bug and got the same fix. `lineadd` now also ends the text at a null, since text that was read and saved again has no `^Z`. (#1905)
- [x] **`sdk/user.h` `User::set_name`:** `strcpy` into `name[31]` with no length check. The feedback prompt in `lilo.cpp` allowed 31 characters, so it overflowed by one byte. Now truncates with `to_char_array`, as do `real_name`, `callsign`, `note`, `macro` and `email_address`, which had the same problem. The real name and email address prompts now stop at what those fields hold (20 and 64 characters), so nothing is cut without the user seeing it. (#1905)
- [x] **`bbs/message_file.cpp` `savefile`:** `gati[128]` overflowed the stack for messages of more than 127 blocks (65,024 bytes). Now has room for a whole GAT section. It also ends the text with a `^Z` if it has none, as `sdk/msgapi` does: moved and copied messages lost theirs, and WWIV 4.x needs it on disk to find the end of the text. A message too large for one section now fails right away; it used to grow the file to about 1 GB first. (#1905)
- [x] **`sdk/msgapi/type2_text.cpp` `savefile`** (#1833): reported success, pointing at unwritten space, when no section had room for the message. Now returns `nullopt`. The BBS's own `savefile` is handled in #1879. (#1905)
- [x] **`bbs/xferovl.cpp:434-456`:** `ext` is a fixed 4096-byte `BbsAllocA` buffer. Every extended-description line is `strcat`'d into it with no bounds check, so a long description file overflows the heap. Fix: use a `std::string ext` and `+=`. (Also removed its `BbsAllocA` and `strtok`.)
- [x] **`bbs/dropfile.cpp:214,224`:**
  - `sprintf(pcb.openbps, "%-5.5s")` writes 6 bytes into `char[5]`.
  - `sprintf(pcb.firstname, "%-15.15s")` writes 16 bytes into `char[15]`.
  - Both only work because the next field happens to be overwritten afterwards.
  - `strtok` can return `nullptr` for an empty name, which is then passed to `sprintf`.
  - Fix: add a helper that fills a fixed-width field with no terminator (`std::string` → `memcpy` padded).
- [x] **`bbs/message_file.cpp:247-255`:** `strcpy(&b[j], line.c_str())` copies into a `calloc`'d block without checking `line.size()`. Fix: use a `std::vector<char>` or `std::array` with an explicit length check.
- [x] **`bbs/netsup.cpp:300-390`:** `strcpy`/`strcat`/`sprintf` into fixed `newname`/`qn`/`on`/`nm` buffers built from network message text, so remote input reaches the overflow. Fix: rewrite with `std::string` and `fmt::format`.
