/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)1998-2022, WWIV Software Services            */
/*                                                                        */
/*    Licensed  under the  Apache License, Version  2.0 (the "License");  */
/*    you may not use this  file  except in compliance with the License.  */
/*    You may obtain a copy of the License at                             */
/*                                                                        */
/*                http://www.apache.org/licenses/LICENSE-2.0              */
/*                                                                        */
/*    Unless  required  by  applicable  law  or agreed to  in  writing,   */
/*    software  distributed  under  the  License  is  distributed on an   */
/*    "AS IS"  BASIS, WITHOUT  WARRANTIES  OR  CONDITIONS OF ANY  KIND,   */
/*    either  express  or implied.  See  the  License for  the specific   */
/*    language governing permissions and limitations under the License.   */
/*                                                                        */
/**************************************************************************/

#ifndef INCLUDED_CORE_FILE_H
#define INCLUDED_CORE_FILE_H

#include "core/file_lock.h"
#include "core/wwivport.h"
#include <cstdint>
#include <ctime>
#include <expected>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

#ifndef MAX_PATH
#define MAX_PATH 260
#endif

#if !defined(_WIN32) && !defined(__OS2__)
#if !defined(O_BINARY)
#define O_BINARY 0
#endif
#if !defined(O_TEXT)
#define O_TEXT 0
#endif
#endif // !_WIN32 && !__OS2__

namespace wwiv::core {


/**
 * Creates a full std::filesystem::path of directory_name + file_name ensuring that any
 * path separators are added as needed.
 */
std::filesystem::path FilePath(const std::filesystem::path& directory_name,
                                   const std::filesystem::path& file_name);

/**
 * File: Provides a high level, cross-platform common wrapper for file handling using C++.
 *
 * Example:
 *   File f("/opt/wwiv/bbs/config.dat");
 *   if (!f) { LOG(FATAL) << "config.dat does not exist!"; }
 *   if (!f.Read(config, sizeof(configrec)) { LOG(FATAL) << "unable to load config.dat"; }
 *   // No need to close f since when f goes out of scope it'll close automatically.
 */
class File final {
public:
  /**
   * How to open a file: File::modeReadOnly, File::modeBinary and so on,
   * combined with |. A scoped enum, so a plain int or a share mode won't
   * compile in its place. The values are the platform's O_* flags.
   */
  enum class Mode : int {};
  /** Sharing for the open file: one of the File::share* values. */
  enum class Share : int {};

  // Constants
  static const Mode modeDefault;
  static const Mode modeUnknown;
  static const Mode modeAppend;
  static const Mode modeBinary;
  static const Mode modeCreateFile;
  static const Mode modeReadOnly;
  static const Mode modeReadWrite;
  static const Mode modeText;
  static const Mode modeWriteOnly;
  static const Mode modeTruncate;
  static const Mode modeExclusive;

  static const Share shareUnknown;
  static const Share shareDenyReadWrite;
  static const Share shareDenyWrite;
  static const Share shareDenyRead;
  static const Share shareDenyNone;

  static const int permReadWrite;

  enum class Whence : int { begin = SEEK_SET, current = SEEK_CUR, end = SEEK_END };

  static const int invalid_handle;

  static const char pathSeparatorChar;

  // Types.  This should eventually switch to a type supporting
  // Large files.   long is what off_t was.
  using size_type = ssize_t;

  // Constructor/Destructor

  /** Constructs a file from a path. */
  explicit File(std::filesystem::path full_path_name);
  /** Destructs File. Closes any open file handles. */
  File(File&& other) noexcept;
  File& operator=(File&& other) noexcept;

  ~File();

  // Public Member functions
  /**
   * Opens the file. On failure, returns the error from the operating system, which
   * error().message() describes. An expected<void> tests true on success, so
   * `if (!file.Open(...))` works.
   */
  [[nodiscard]] std::expected<void, std::error_code> Open(Mode mode = modeDefault,
                                                         Share share = shareUnknown);
  void Close() noexcept;
  [[nodiscard]] bool IsOpen() const noexcept;

  size_type Read(void* buf, size_type size);
  size_type Write(const void* buffer, size_type count);

  size_type Write(const std::string& s) { return this->Write(s.data(), s.length()); }

  size_type Writeln(const void* buffer, size_type count) {
    auto ret = this->Write(buffer, count);
    ret += this->Write("\r\n", 2);
    return ret;
  }

  size_type Writeln(const std::string& s) { return this->Writeln(s.c_str(), s.length()); }

  [[nodiscard]] size_type length() const noexcept;
  size_type Seek(size_type offset, Whence whence);
  bool set_length(size_type l);
  [[nodiscard]] size_type current_position() const;

  [[nodiscard]] bool Exists() const noexcept;

  [[nodiscard]] time_t last_write_time() const;
  bool set_last_write_time(time_t last_write_time) noexcept;

  std::unique_ptr<FileLock> lock(FileLockType lock_type);

  /** Returns the file path as a std::string path */
  [[nodiscard]] std::string full_pathname() const noexcept;

  /** Returns the file path as a std::filesystem path */
  [[nodiscard]] const std::filesystem::path& path() const noexcept { return full_path_name_; }

  // operators

  /** Returns true if the file is open */
  explicit operator bool() const noexcept { return IsOpen(); }
  friend std::ostream& operator<<(std::ostream& os, const File& f);

  // static functions
  /**
   * Removes a file or empty directory referred to by path.
   * If force is true, then also reset the permissions to Read/Write before
   * calling delete in case the permissions were read-only.
   */
  static bool Remove(const std::filesystem::path& path, bool force = false);
  static bool Rename(const std::filesystem::path& origFileName,
                     const std::filesystem::path& newFileName);
  /**
   * Renames origFileName to newFileName only if newFileName does not already
   * exist. Unlike Rename, which replaces an existing destination on POSIX
   * systems, this never overwrites the destination. Returns false, leaving
   * both files unchanged, if the destination exists, the source does not
   * exist, or the two names are the same.
   */
  static bool RenameNoReplace(const std::filesystem::path& origFileName,
                              const std::filesystem::path& newFileName);
  [[nodiscard]] static bool Exists(const std::filesystem::path& p);
  [[nodiscard]] static bool ExistsWildcard(const std::filesystem::path& wildCard);
  static bool Copy(const std::filesystem::path& from,
                   const std::filesystem::path& to);
  static bool Move(const std::filesystem::path& from,
                   const std::filesystem::path& to);

  static bool SetFilePermissions(const std::filesystem::path& path, int perm);

  [[nodiscard]] static std::string EnsureTrailingSlash(const std::filesystem::path& path);
  [[nodiscard]] static std::filesystem::path current_directory();
  static bool set_current_directory(const std::filesystem::path& dir);
  [[nodiscard]] static std::string FixPathSeparators(const std::string& path);

  /**
   * Returns true if the path p is in absolute form.
   */
  [[nodiscard]] static bool is_absolute(const std::filesystem::path& p);

  /**
   * Returns a new path referencing the same path as p.
   */
  [[nodiscard]] static std::filesystem::path absolute(const std::filesystem::path& p);

  /**
   * Returns a new path referencing the same path as base / relative.
   */
  [[nodiscard]] static std::filesystem::path absolute(const std::filesystem::path& base,
                                                      const std::filesystem::path& relative);

  // Time the file was created.
  [[nodiscard]] static time_t creation_time(const std::filesystem::path& path);

  [[nodiscard]] static time_t last_write_time(const std::filesystem::path& path);
  [[nodiscard]] static bool set_last_write_time(const std::filesystem::path& path,
                                                time_t last_write_time) noexcept;

  /**
   * Returns an canonical absolute path.
   *
   * That means there are no dot or dot-dots or double-slashes in a non-UNC
   * portion of the path.  On POSIX systems, this is congruent with how
   * realpath behaves.
   */
  [[nodiscard]] static std::filesystem::path canonical(const std::filesystem::path& path);

  /**
   * Creates the directory {path} by creating the leaf most directory.
   *
   * Returns true if the new directory is created.
   * Also returns true if there is nothing to do. This is unlike
   * filesystem::mkdir which returns false if {path} already exists.
   */
  static bool mkdir(const std::filesystem::path& path);

  /**
   * Creates the directory {path} and all parent directories needed
   * along the way.
   *
   * Returns true if the new directory is created.
   * Also returns true if there is nothing to do. This is unlike
   * filesystem::mkdir which returns false if {path} already exists.
   */
  static bool mkdirs(const std::filesystem::path& path);

  /**
   * Creates the directory {path} by calling File::mkdir on the
   * full pathname of this file object.
   */
  static bool mkdir(const File& dir) { return mkdir(dir.full_pathname()); }

  /**
   * Creates the directory {path} by calling File::mkdirs on the
   * full pathname of this file object.
   */
  static bool mkdirs(const File& dir) { return mkdirs(dir.full_pathname()); }

  /**
   * Returns the free space in kilobytes (1 = 1024 free bytes), or 0 if it
   * can't be found. int64_t, not long: long is 32 bits on Windows, which
   * would overflow past 2 TB.
   */
  [[nodiscard]] static int64_t freespace_for_path(const std::filesystem::path& p);
  [[nodiscard]] static bool is_directory(const std::filesystem::path& path) noexcept;

  /** For debugging and testing only */
  [[nodiscard]] int handle() const noexcept { return handle_; }

private:
  // Helper functions
  [[nodiscard]] static bool IsFileHandleValid(int handle) noexcept;

private:
  int handle_{-1};
  std::filesystem::path full_path_name_;
};

constexpr File::Mode operator|(File::Mode a, File::Mode b) noexcept {
  return static_cast<File::Mode>(std::to_underlying(a) | std::to_underlying(b));
}
constexpr File::Mode operator&(File::Mode a, File::Mode b) noexcept {
  return static_cast<File::Mode>(std::to_underlying(a) & std::to_underlying(b));
}
constexpr File::Mode& operator|=(File::Mode& a, File::Mode b) noexcept { return a = a | b; }

/** Makes a backup of path using a custom suffix with the time and date */
bool backup_file(const std::filesystem::path& from, int max_backups = 0);

} // namespace

#endif
