# Proposal: long filenames in file areas

Status: draft

Issue: #402

## Problem

File areas can only hold 8.3 names. A caller who uploads `Trade Wars 2002 v3.13.zip` gets a shortened name, and FTN file echoes send long names that we have to cut.

The limit is in several places:

| Place | Limit |
|---|---|
| `uploadsrec` and `ext_desc_type` in `sdk/vardec.h` | `char[13]` names in a fixed on-disk layout |
| `FileName` and `align()` in `sdk/files/file_record.cpp` | Every name is cut to 8.3 and compared in padded form |
| `FilePath()` | The path on disk is built from the 8.3 name, in lower case |
| `Allow` (`allow.dat`) | 13-byte names |
| `bbs/` prompts and transfers | Input is 12 characters, and received files are renamed to 8.3 |
| FTN file echoes (TIC) | The long name only goes in the extended description (#1946) |

`.dir` can't just get longer names, because older programs read its records at fixed offsets.

## Proposal

Keep file records in one SQLite database, `data/files.db`, with a long and a short name for each file. The database is the master. Every change also rewrites that area's `.dir` and `.ext`, so older programs can still read them.

That means every change, not only uploads: edits, moves, deletes, sorts and download counts are in `.dir` too.

## Database

```sql
CREATE TABLE areas (
  id           INTEGER PRIMARY KEY,
  filename     TEXT NOT NULL UNIQUE COLLATE NOCASE,  -- directory_t.filename
  sort         INTEGER NOT NULL DEFAULT 3,           -- FileAreaSortType::DATE_DESC
  mirror_dirty INTEGER NOT NULL DEFAULT 0,           -- .dir/.ext need writing
  dir_hash     TEXT NOT NULL DEFAULT '',             -- .dir as we last wrote it
  ext_hash     TEXT NOT NULL DEFAULT ''
);

CREATE TABLE files (
  id              INTEGER PRIMARY KEY AUTOINCREMENT, -- never used again after a delete
  area_id         INTEGER NOT NULL REFERENCES areas(id) ON DELETE CASCADE,
  filename        TEXT NOT NULL COLLATE NOCASE,      -- real name on disk, UTF-8
  short_name      TEXT NOT NULL COLLATE NOCASE,      -- foo.zip or longna~1.zip
  description     TEXT NOT NULL DEFAULT '',
  ext_description TEXT NOT NULL DEFAULT '',
  uploaded_by     TEXT NOT NULL DEFAULT '',
  owner_user      INTEGER NOT NULL DEFAULT 0,
  owner_system    INTEGER NOT NULL DEFAULT 0,
  size            INTEGER NOT NULL DEFAULT 0,        -- 64-bit
  uploaded        INTEGER NOT NULL DEFAULT 0,
  file_date       INTEGER NOT NULL DEFAULT 0,
  downloads       INTEGER NOT NULL DEFAULT 0,
  mask            INTEGER NOT NULL DEFAULT 0,
  UNIQUE (area_id, filename),
  UNIQUE (area_id, short_name)
);

CREATE VIRTUAL TABLE files_fts USING fts5(
  filename, description, ext_description,
  content='files', content_rowid='id');              -- kept current by triggers
```

- **Name on disk**: the long name. An old DOS program that opens files itself won't find the ones with long names.
- **Short names**: a name that already fits 8.3 keeps it. Otherwise it gets a Windows-style `longna~1.zip`, unique in its area. It changes only if the file moves to an area where that name is taken. A new file whose own 8.3 name is already some other file's short name gets a generated one too.
- **Same name, different case**: not allowed in one area, because Windows can't store both. `NOCASE` only knows ASCII letters, so adding a file also checks whether the name exists on disk.
- **Allowed characters**: spaces become allowed. Path separators, control characters, Windows device names and `|` (it starts a color code) still aren't. `FilePath()` has to check this too, not only the prompts, so that a damaged record can't lead outside its directory.
- **Sort order**: remembered for each area, newest first by default. Today nothing is remembered: `SortDirs` and `ReverseSortDirs` reorder the records once, and the next upload goes on top again. With this, an area sorted by name stays sorted by name. A file moved to another area is listed by its upload date instead of on top, unless the sysop resets the date during the move.
- **Locking**: SQLite's default rollback journal, with a busy timeout. The faster WAL mode [doesn't work over a network drive](https://www.sqlite.org/wal.html). Writes start with `BEGIN IMMEDIATE`, because a read that turns into a write can fail at once instead of waiting.

## Keeping `.dir` and `.ext` in step

WWIV 5 writes `.dir` and `.ext` for older programs to read. It doesn't take changes back from them, but it does notice them:

1. In one transaction, save the change and set `mirror_dirty`. If `mirror_dirty` wasn't already set, first compare `.dir` and `.ext` with their stored hashes. If one doesn't match, another program edited it: log a warning with the area and file name, and keep the edited file as a backup.
2. In a second transaction, write both files to temporary names, rename them into place, store the new hashes and clear `mirror_dirty`.

The write lock is held for all of step 2, so two nodes can't write the same mirror at once. After a crash, the next open sees `mirror_dirty` and does step 2 again, without a false warning.

Opening an area makes the same comparison, inside a read transaction so that another node can't rewrite the files halfway through. If they don't match, it logs the warning, keeps the backup, sets `mirror_dirty` and does step 2, so each edit is logged once.

An area that isn't in the database yet is imported from its `.dir` and `.ext` once, so upgrading needs no separate converter. A `.dir` can list the same name twice. The import keeps the first one, which is the newest in an unsorted area, and logs the others.

- A `.dir` that is missing or damaged is written again from the database. So deleting an area in the directory editor has to delete its row in `areas` too (with `PRAGMA foreign_keys=ON`, which also deletes its files), or the area would come back.
- The mirror cuts what doesn't fit: descriptions to 58 characters, extended descriptions to under 10,000 bytes, and sizes to 4 GB.
- If `files.db` is lost, it can be rebuilt from the mirror, but without long names. It belongs in the normal backups.

## Code

SQL stays in one class. `FileArea` keeps its interface, so callers can move over a few at a time.

```cpp
// core/sqlite.h: small RAII wrappers over the C API, no ORM.
class Database; class Statement; class Transaction;

// sdk/files/file_store.h: the only file that knows the SQL.
class FileStore {
public:
  static std::unique_ptr<FileStore> Open(const std::filesystem::path& datadir);
  std::vector<FileRecord> List(const std::string& area, FileAreaSortType sort);
  std::optional<FileRecord> Find(const std::string& area, const std::string& name); // long or short
  bool Add(const std::string& area, FileRecord& f);   // sets id and short_name
  bool Update(const FileRecord& f);                   // by id, one row
  bool Delete(int64_t id);
  bool Move(int64_t id, const std::string& to_area);
  bool IncrementDownloads(int64_t id);                // safe with several nodes
  std::vector<FileRecord> Search(const std::string& query, const std::vector<std::string>& areas,
                                 int limit);
};
```

- `FileRecord` gains `id()`, `long_filename()` and `ext_description()`. `u()` stays until its last caller is gone.
- `FilePath(dir, FileRecord)` uses the long name. Most callers already go through it.
- `FileArea::Save()` writes only the rows that changed.
- `Search` takes the areas the caller may see, so a search can't reveal files in a hidden area.

## What callers see

- **Lists**: names are shortened to fit the column and keep their extension. Wider terminals get a wider column. File details show the full name.
- **Prompts and masks**: either name works, so `longna~1.zip` and `long*` both find the file.
- **Uploads**: Zmodem and Ymodem keep the name that the sender gives.
- **TIC**: `Lfile` or `Fullname` becomes the long name.
- **Search**: a new command searches names and descriptions in every area the caller can see, best match first.

## Search

Full-text search (SQLite's FTS5) is worth including from the start. A trial of this schema with 50,000 made-up files in 100 areas, using Python and SQLite 3.55, gave:

| Operation | Result |
|---|---|
| One-word search, best 50 by rank | 2 ms |
| List a 500-file area | 2 ms |
| Save one download count | 0.5 ms |
| Import all 50,000 files | 5 s |
| Database size | 62 MB |

These times don't include writing the mirror.

## Alternatives considered

| Option | For | Against |
|---|---|---|
| JSON file beside each `.dir` with the extra fields | Smallest change, matches our other config | Two files to keep in step, no search |
| `.dir` stays the master, SQLite is only an index | Easy to back out | Long names would live only in the index, so it isn't really just an index |
| One SQLite database per area | Areas can be copied one at a time | Search has to open every area |
| New binary record, as Synchronet did | No dependency | We'd write our own locking, index and search |

Synchronet moved to a new format in v3.19. It stores full names and [indexes the first 64 characters](https://wiki.synchro.net/history:newfilebase). ENiGMA½ uses SQLite, with [full-text search of its file bases](https://raw.githubusercontent.com/NuSkooler/enigma-bbs/master/README.md).

## Not in the first version

- **Vector search.** It needs a model that turns each description and query into numbers, so we'd ship one with the BBS or call a paid service, for descriptions that are mostly a line or two. The usual add-on, [sqlite-vec](https://github.com/asg017/sqlite-vec), still warns of breaking changes. It can be added later as one more table keyed by `files.id`.
- **Finding duplicate files** by a hash of their contents. That is one more column when we want it.
- **A sort order for each caller.**

## Things to watch

- **Network drives**: SQLite [advises against them](https://sqlite.org/useovernet.html) in any mode, so the docs need a warning for BBSes that share `data/` between machines.
- **Going back**: each step below can be released by itself. Going back to an older WWIV is safe until long names are turned on. After that, see the next section.
- **Dependency**: SQLite is public domain. The vcpkg baseline we pin has 3.54.1, with FTS5 as an option.

## Going back to an older WWIV

An older WWIV opens the short name from `.dir`, in lower case. Once long names are on, files with long names aren't on disk under that name, so `wwivutil files shortnames` adds it. The sysop runs it before going back:

- **Linux**: a symlink from the short name to the long name.
- **Windows**: [`SetFileShortName`](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-setfileshortnamew) gives the file the short name we have in `.dir`. We can't rely on the ones Windows makes, because they may be turned off for the drive and may not match ours. It needs no special permissions, but the file has to be opened with `DELETE` access and `FILE_FLAG_BACKUP_SEMANTICS`. (Microsoft's page says that Windows before version 1903 also needed the restore privilege.) It only works on NTFS. If it fails, the command makes a hard link.

`wwivutil files shortnames --remove` takes the links away after upgrading again. They aren't there all the time because "upload all files" could add each link as a new file.

- If the older version deletes a file that has a link, only the link goes away and the file stays on disk. With a Windows short name, the file itself is deleted.
- What changed in `.dir` meanwhile is treated as an outside edit and not imported. A sysop who wants those changes has to delete `files.db` before upgrading, which loses the long names.

## Open questions

- Does `SetFileShortName` work on a drive where short names are turned off? This decides how often the hard link is needed. It needs a test on Windows.
- Does SQLite build for OS/2? If not, OS/2 could stay on `.dir` and 8.3 names.
- How long does rewriting the mirror take for a very large area, since each download count rewrites it?

## Work

- [x] Stop nodes losing each other's file area changes, and stop TIC files with long names replacing each other (#1946).
- [x] Move the listing, tagging, batch and upload code in `bbs/` from the raw `uploadsrec` to `FileRecord`. Nothing changes for callers (#1949).
- [ ] Add `core/sqlite` and `FileStore`, with the first import, the mirror and the edit warning. Tests with round trips of real `.dir` files, duplicate names, two nodes, and a crash between the two steps.
- [ ] Switch `FileArea` to `FileStore`, along with the directory editor, `wwivutil fix` and `wwivutil files`. Names are still 8.3.
- [ ] Turn on long names: paths, prompts, lists, transfers, `allow.dat` and TIC.
- [ ] Add `wwivutil files shortnames` for going back to an older WWIV. It ships together with long names.
- [ ] Add the search command.
- [ ] Docs: long names, `files.db` in backups, `.dir` edits not being read, and network drives.
