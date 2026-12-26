/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)1998-2022, WWIV Software Services             */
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
#include "core/wfndfile.h"

#include <cstdlib>
#include <cstring>
#include <string>

#include <dirent.h>
#include <fnmatch.h>
#include <libgen.h>
#include <limits.h>
#include <iostream>
#include <sys/stat.h>
#include "core/file.h"
#include "core/log.h"
#include "core/strings.h"

using namespace wwiv::core;
using namespace wwiv::strings;

//////////////////////////////////////////////////////////////////////////////
//
// Local functions
//

// The entry's file type bits, in st_mode form, or 0 if unknown.
static mode_t entry_type([[maybe_unused]] const std::string& dir, const struct dirent* ent) {
#ifdef _DIRENT_HAVE_D_TYPE
  return DTTOIF(ent->d_type);
#else
  struct stat s{};
  const auto fullpath = FilePath(dir, ent->d_name).string();
  return stat(fullpath.c_str(), &s) == 0 ? s.st_mode : 0;
#endif // _DIRENT_HAVE_D_TYPE
}

static bool fname_ok(const std::string& dir, const std::string& filespec, WFindFileTypeMask mask,
                     const struct dirent* ent) {
  if (IsEquals(ent->d_name, ".") || IsEquals(ent->d_name, "..")) {
    return false;
  }

  if (mask != WFindFileTypeMask::WFINDFILE_ANY) {
    const auto mode = entry_type(dir, ent);
    if (S_ISDIR(mode) && mask != WFindFileTypeMask::WFINDFILE_DIRS) {
      return false;
    }
    if (S_ISREG(mode) && mask != WFindFileTypeMask::WFINDFILE_FILES) {
      return false;
    }
  }
#if defined(__sun)
  const auto result = fnmatch(filespec.c_str(), ent->d_name, FNM_PATHNAME | FNM_IGNORECASE);
#else
  const auto result = fnmatch(filespec.c_str(), ent->d_name, FNM_PATHNAME | FNM_CASEFOLD);
#endif
  VLOG(3) << "fnmatch: " << filespec << ";" << ent->d_name << "; " << result << "\r\n";
  return result == 0;
}

bool WFindFile::open(const std::filesystem::path& filespec, WFindFileTypeMask nTypeMask) {
  // Release the entries from an earlier open() before scandir allocates new ones.
  close();
  __open(filespec, nTypeMask);
  filename_.clear();

  {
    char path[FILENAME_MAX];
    to_char_array(path, filespec.string());
    dir_ = dirname(path);
  }
  {
    char path[FILENAME_MAX];
    to_char_array(path, filespec.string());
    filespec_ = basename(path);
  }

  // scandir's filter can't be told what to look for except through a global,
  // which other threads could change. Read every entry and filter them here.
  const auto dir = dir_.string();
  nMatches = scandir(dir.c_str(), &entries, nullptr, alphasort);
  if (nMatches < 0) {
    perror("scandir");
    entries = nullptr;
    nMatches = 0;
    return false;
  }
  const auto spec = filespec_.string();
  auto kept = 0;
  for (auto i = 0; i < nMatches; i++) {
    if (fname_ok(dir, spec, type_mask_, entries[i])) {
      entries[kept++] = entries[i];
    } else {
      free(entries[i]);
    }
  }
  nMatches = kept;
  nCurrentEntry = 0;

  next();
  return nMatches > 0;
}

bool WFindFile::next() {
  if (nCurrentEntry >= nMatches) {
    return false;
  }
  struct dirent* entry = entries[nCurrentEntry++];

  filename_ = entry->d_name;
  file_type_ = entry_type(dir_.string(), entry);
  // d_reclen is the size of the directory entry, not of the file.
  struct stat s{};
  file_size_ = stat(FilePath(dir_, entry->d_name).c_str(), &s) == 0 ? static_cast<long>(s.st_size) : 0;

  return true;
}

bool WFindFile::close() {
  // scandir allocates the array and each entry with malloc.
  for (int i = 0; i < nMatches; i++) {
    free(entries[i]);
  }
  free(entries);
  entries = nullptr;
  nMatches = 0;
  nCurrentEntry = 0;
  __close();
  return true;
}

bool WFindFile::IsDirectory() const {
  if (nCurrentEntry > nMatches) {
    return false;
  }
  return S_ISDIR(file_type_);
}

bool WFindFile::IsFile() const {
  if (nCurrentEntry > nMatches) {
    return false;
  }
  return S_ISREG(file_type_);
}
