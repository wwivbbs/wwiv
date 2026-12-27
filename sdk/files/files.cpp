/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*           Copyright (C)2020-2022, WWIV Software Services               */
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
/**************************************************************************/
#include "sdk/files/files.h"

#include "dirs.h"
#include "core/datafile.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/vardec.h"
#include "sdk/files/files_ext.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::sdk::files {

FileApi::FileApi(const std::filesystem::path& data_directory)
: data_directory_(data_directory) {
  clock_ = std::make_unique<SystemClock>();
};

bool FileApi::Exist(const std::string& filename) const {
  return File::Exists(::FilePath(data_directory_, StrCat(filename, ".dir")));
}

bool FileApi::Exist(const directory_t& dir) const {
  return Exist(dir.filename);
}

bool FileApi::Create(const std::string& filename) {
  if (Exist(filename)) {
    return false;
  }

  FileArea area(this, data_directory_, filename);
  // Close should save and write header if needed.
  return area.Close();
}

bool FileApi::Create(const directory_t& dir) {
  return Create(dir.filename);  
}


bool FileApi::Remove(const std::string&) {
  // TODO(rushfan): Implement me.
  return false;
}

std::unique_ptr<FileArea> FileApi::Open(const std::string& filename) {
  if (!Exist(filename)) {
    return {};
  }
  return std::make_unique<FileArea>(this, data_directory_, filename);
}

std::unique_ptr<FileArea> FileApi::Open(const directory_t& dir) {
  return Open(dir.filename);
}

std::unique_ptr<FileArea> FileApi::CreateOrOpen(const directory_t& dir) {
  if (auto o = Open(dir); o) {
    return o;
  }
  if (Create(dir)) {
    return Open(dir);
  }
  return {};
}

const Clock* FileApi::clock() const noexcept {
  return clock_.get();  
}

void FileApi::set_clock(std::unique_ptr<Clock> clock) {
  clock_ = std::move(clock);
}

FileAreaHeader::FileAreaHeader(const uploadsrec& u) : u_(u) {}

bool FileAreaHeader::FixHeader(const Clock& clock, uint32_t num_files) {
  // Always overwrite marker.
  to_char_array(u_.filename, "|MARKER|");
  if (u_.daten == 0) {
    const auto now = clock.Now();
    u_.daten = now.to_daten_t();
  }
  u_.numbytes = num_files;
  return true;
}

void FileAreaHeader::set_daten(daten_t d) {
  u_.daten = d;
}

daten_t FileAreaHeader::daten() const {
  return u_.daten;
}

// Delegates to other constructor
FileArea::FileArea(FileApi* api, const std::filesystem::path& data_directory, const directory_t& dir)
    : FileArea(api, data_directory, dir.filename) {
  dir_ = dir; 
}

// Real constructor that does all of the work.
FileArea::FileArea(FileApi* api, const std::filesystem::path& data_directory,
                   const std::string& filename)
    : api_(api), data_directory_(data_directory), base_filename_(filename),
      filename_(StrCat(filename, ".dir")) {
  open_ = Load();
  // Load up extended descriptions
  ext_desc();
}


// ReSharper disable once CppMemberFunctionMayBeConst
bool FileArea::FixFileHeader() {
  return header_->FixHeader(*api_->clock(), files_.empty() ? 0 : stl::size_as<uint32_t>(files_) - 1);
}

FileAreaHeader& FileArea::header() const {
  return *header_;
}

bool FileArea::Load() {
  dirty_ = false;
  changes_.clear();
  replace_all_ = false;

  if (auto file = DataFile<uploadsrec>(path(), File::modeReadOnly | File::modeBinary)) {
    if (file.ReadVector(files_)) {
      open_ = true;
    }
  }
  if (files_.empty()) {
    files_.emplace_back();
    open_ = dirty_ = true;
  }
  header_ = std::make_unique<FileAreaHeader>(files_.front());
  header_->FixHeader(*api_->clock(), files_.empty() ? 0 : stl::size_as<uint32_t>(files_) - 1);
  return open_;
}

bool FileArea::Close() {
  if (open_ && dirty_) {
    const auto r = Save();
    ext_desc_.reset();
    open_ = false;
    return r;
  }
  return true;
}

// ReSharper disable once CppMemberFunctionMayBeStatic
bool FileArea::Lock() { return false; }
// ReSharper disable once CppMemberFunctionMayBeStatic
bool FileArea::Unlock() { return false; }

int FileArea::number_of_files() const {
  if (!open_) {
    return 0;
  }

  if (files_.empty()) {
    return 0;
  }

  return wwiv::stl::size_as<int32_t>(files_) - 1;
}

typedef std::function<bool(const uploadsrec& l, const uploadsrec& r)> UlrCompare;

std::map<FileAreaSortType, UlrCompare> CreateSortFunctions() {
  std::map<FileAreaSortType, UlrCompare> m;
  m.emplace(FileAreaSortType::DATE_ASC, [](const uploadsrec& l, const uploadsrec& r){
    return l.daten < r.daten;
  });
  m.emplace(FileAreaSortType::DATE_DESC, [](const uploadsrec& l, const uploadsrec& r){
    return r.daten < l.daten;
  });
  m.emplace(FileAreaSortType::FILENAME_ASC, [](const uploadsrec& l, const uploadsrec& r){
    return StringCompare(l.filename, r.filename) < 0;
  });
  m.emplace(FileAreaSortType::FILENAME_DESC, [](const uploadsrec& l, const uploadsrec& r){
    return StringCompare(r.filename, l.filename) < 0;
  });
  return m;
}

static void SortFiles(std::vector<uploadsrec>& files, FileAreaSortType type) {
  const auto compare_funcs = CreateSortFunctions();
  // stl::at didn't work
  const auto& f = compare_funcs.at(type);
  std::sort(std::begin(files) + 1, std::end(files), f);
}

bool FileArea::Sort(FileAreaSortType type) {
  if (files_.size() <= 1) {
    return false;
  }

  SortFiles(files_, type);
  changes_.push_back({.before = std::nullopt, .after = std::nullopt, .sort = type});
  dirty_ = true;
  return true;
}

// File specific
FileRecord FileArea::ReadFile(int num) {
  return FileRecord(wwiv::stl::at(files_, num));
}

bool FileArea::AddFile(const FileRecord& f) {
  if (files_.size() <= 1) {
    files_.push_back(f.u());
  } else {
    files_.insert(std::begin(files_) + 1, f.u());
  }
  header_->set_num_files(stl::size_as<uint32_t>(files_) - 1);
  header_->set_daten(std::max(header_->daten(), f.u().daten));
  changes_.push_back({.before = std::nullopt, .after = f.u(), .sort = std::nullopt});
  dirty_ = true;
  return true;
}

bool FileArea::AddFile(FileRecord& f, const std::string& ext_desc) {
  f.set_extended_description(!ext_desc.empty());
  if (!AddFile(f)) {
    return false;
  }
  if (ext_desc.empty()) {
    return true;
  }
  return AddExtendedDescription(f, ext_desc);
}

bool FileArea::UpdateFile(FileRecord& f, int num) {
  changes_.push_back({.before = files_.at(num), .after = f.u(), .sort = std::nullopt});
  files_.at(num) = f.u();
  header_->set_daten(std::max(header_->daten(), f.u().daten));
  dirty_ = true;
  return true;
}

bool FileArea::UpdateFile(FileRecord& f, int num, const std::string& ext_desc) {
  f.set_extended_description(!ext_desc.empty());
  if (!UpdateFile(f, num)) {
    return false;
  }
  if (ext_desc.empty()) {
    return true;
  }
  // Delete any old description before adding new ones.
  DeleteExtendedDescription(f, num);
  return AddExtendedDescription(f, num, ext_desc);
}

bool FileArea::DeleteFile(const FileRecord& f, int file_number) {
  if (!ValidateFileNum(f, file_number)) {
    return false;
  }
  return DeleteFile(file_number);
}

bool FileArea::DeleteFile(int file_number) {
  const auto old = stl::at(files_, file_number);
  if (!stl::erase_at(files_, file_number)) {
    return false;
  }
  changes_.push_back({.before = old, .after = std::nullopt, .sort = std::nullopt});
  // Attempt to delete the extended descriptions if they existed.
  if (old.mask & mask_extended) {
    DeleteExtendedDescription(old.filename);
  }
  dirty_ = true;
  header_->set_num_files(files_.empty() ? 0 : stl::size_as<uint32_t>(files_) - 1);

  return true;
}

std::optional<FileAreaExtendedDesc*> FileArea::ext_desc(bool reload) {
  if (!open_) {
    return std::nullopt;
  }
  if (!ext_desc_ || reload) {
    ext_desc_ = std::make_unique<FileAreaExtendedDesc>(
      api_, data_directory_, base_filename_, number_of_files());
  }
  return {ext_desc_.get()};
}

bool FileArea::AddExtendedDescription(FileRecord& f, int num, const std::string& text) {
  if (!ValidateFileNum(f, num)) {
    return false;
  }
  const auto r = AddExtendedDescription(f, text);
  const auto need_ext_desc_set = !f.has_extended_description();
  f.set_extended_description(true);
  if (need_ext_desc_set && num > 0) {
    UpdateFile(f, num);
  }
  return r;
}

bool FileArea::AddExtendedDescription(const std::string& file_name, const std::string& text) {
  auto o = ext_desc();
  if (!o) {
    return false;
  }
  return o.value()->AddExtended(file_name, text);
}

bool FileArea::AddExtendedDescription(const FileRecord& f, const std::string& text) {
  return AddExtendedDescription(f.aligned_filename(), text);
}

bool FileArea::AddExtendedDescription(const FileName& f, const std::string& text) {
  return AddExtendedDescription(f.aligned_filename(), text);
}

bool FileArea::DeleteExtendedDescription(FileRecord& f, int num) {
  if (!ValidateFileNum(f, num)) {
    return false;
  }
  const auto result = DeleteExtendedDescription(f.aligned_filename());
  f.set_extended_description(false);
  if (num > 0) {
    UpdateFile(f, num);
  }
  return result;
}

bool FileArea::DeleteExtendedDescription(const std::string& file_name) {
  auto o = ext_desc();
  if (!o) {
    return false;
  }
  return o.value()->DeleteExtended(file_name);
}

bool FileArea::DeleteExtendedDescription(const FileName& f) {
  return DeleteExtendedDescription(f.aligned_filename());
}

std::optional<std::string> FileArea::ReadExtendedDescriptionAsString(FileName& f) {
  return ReadExtendedDescriptionAsString(f.aligned_filename());
}

std::optional<std::string> FileArea::ReadExtendedDescriptionAsString(FileRecord& f) {
  return ReadExtendedDescriptionAsString(f.aligned_filename());
}

std::optional<std::string> FileArea::ReadExtendedDescriptionAsString(
    const std::string& aligned_name) {
  auto o = ext_desc();
  if (!o) {
    return std::nullopt;
  }
  return o.value()->ReadExtended(aligned_name);
}

const std::vector<uploadsrec>& FileArea::raw_files() const {
  return files_;
}

bool FileArea::set_raw_files(std::vector<uploadsrec> nf) {
  files_ = std::move(nf);
  replace_all_ = true;
  return true;
}

std::optional<int> FileArea::FindFile(const FileRecord& f) {
  return FindFile(f.aligned_filename());
}

std::optional<int> FileArea::FindFile(const FileName& f) {
  return FindFile(f.aligned_filename());
}

std::optional<int> FileArea::FindFile(const std::string& file_name) {
  for (auto i = 0; i < stl::ssize(files_); i++) {
    if (const auto & c = stl::at(files_, i); file_name == c.filename) {
      return {i};
    }
  }
  return std::nullopt;
}

bool aligned_wildcard_match(const std::string& l, const std::string& r) {
  if (l.size() != 12 || r.size() != 12) {
    LOG(ERROR) << "Invalid params to aligned_wildcard_match: l:'" << l << "'; r:'" << r << "'";
    return false;
  }
  for (auto i = 0; i < 12; i++) {
    if (l[i] != r[i] && l[i] != '?' && r[i] != '?') {
      return false;
    }
  }
  return true;
}

std::optional<int> FileArea::SearchFile(const std::string& filemask, int start_num) {
  if (const auto numf = number_of_files(); numf < 1 || start_num > numf) { // was >=
    return std::nullopt;
  }

  for (auto i = start_num; i < stl::ssize(files_); i++) {
    if (const auto & c = stl::at(files_, i); aligned_wildcard_match(filemask, c.filename)) {
      return {i};
    }
  }
  return std::nullopt;
}


// static
void FileArea::ApplyChange(std::vector<uploadsrec>& files, const Change& change) {
  if (change.sort) {
    SortFiles(files, change.sort.value());
    return;
  }
  if (!change.before) {
    files.insert(std::begin(files) + 1, change.after.value());
    return;
  }

  const auto& before = change.before.value();
  const auto same = [](const uploadsrec& l, const uploadsrec& r) {
    return memcmp(&l, &r, sizeof(uploadsrec)) == 0;
  };
  // Look for the same record first, since an area can list a name twice. If
  // another node changed it, go by the name.
  const auto first = std::begin(files) + 1;
  auto it = std::find_if(first, std::end(files), [&](const auto& u) { return same(u, before); });
  if (it == std::end(files)) {
    it = std::find_if(first, std::end(files),
                      [&](const auto& u) { return IsEquals(u.filename, before.filename); });
  }
  if (it == std::end(files)) {
    // Another node deleted or renamed it.
    return;
  }
  if (!change.after) {
    files.erase(it);
    return;
  }

  auto after = change.after.value();
  // Both nodes may have counted a download.
  const auto downloads =
      static_cast<uint16_t>(it->numdloads + (after.numdloads - before.numdloads));
  after.numdloads = before.numdloads;
  if (!same(after, before)) {
    *it = after;
  }
  it->numdloads = downloads;
}

bool FileArea::Save() {
  // This keeps other nodes out until the file is closed.
  DataFile<uploadsrec> file(path(), File::modeReadWrite | File::modeCreateFile | File::modeBinary);

  if (!file) {
    return false;
  }

  std::vector<uploadsrec> files;
  if (replace_all_) {
    files = files_;
  } else {
    if (!file.ReadVector(files)) {
      LOG(ERROR) << "Unable to read file area: " << path();
      return false;
    }
    if (files.empty()) {
      files.emplace_back();
    }
    for (const auto& change : changes_) {
      ApplyChange(files, change);
    }
  }

  // Update Header
  FixFileHeader();
  files_.at(0) = header_->u();
  auto header = *header_;
  header.set_daten(std::max(header.daten(), files.front().daten));
  header.FixHeader(*api_->clock(), stl::size_as<uint32_t>(files) - 1);
  files.front() = header.u();

  // Shorten the file before closing it, or another node could add to it in between.
  if (!file.Seek(0) || !file.WriteVector(files) ||
      !file.file().set_length(stl::ssize(files) * static_cast<int>(sizeof(uploadsrec)))) {
    return false;
  }
  changes_.clear();
  replace_all_ = false;
  dirty_ = false;
  return true;
}

std::filesystem::path FileArea::path() const noexcept {
  return ::FilePath(data_directory_, filename_);
}

std::filesystem::path FileArea::ext_path() {
  const auto e = ext_desc(false);
  if (!e) {
    auto p = path();
    return p.replace_extension(".ext");
  }
  return e.value()->path();
}

bool FileArea::ValidateFileNum(const FileRecord& f, int num) {
  if (const auto & o = stl::at(files_, num); f.aligned_filename() != o.filename) {
    LOG(ERROR) << "Mismatched File call for " << f.aligned_filename() << " vs: " << o.filename
               << " at pos: " << num;
    return false;
  }
  return true;
}


} // namespace wwiv::sdk::files
