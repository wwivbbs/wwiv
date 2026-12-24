/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*                Copyright (C)2026, WWIV Software Services               */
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
#include "sdk/msgapi/type2_pack.h"

#include "core/file.h"
#include "core/log.h"
#include "core/scope_exit.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/vardec.h"
#include "sdk/msgapi/type2_text.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <system_error>
#include <vector>

namespace wwiv::sdk::msgapi {

using namespace wwiv::core;
using namespace wwiv::strings;

namespace {

constexpr int MAX_SECTIONS = 1024;
constexpr gati_t LAST_BLOCK = 0xffff;

using Block = std::array<char, MSG_BLOCK_SIZE>;
using Gat = std::vector<gati_t>;

File::size_type gat_pos(int section) { return static_cast<File::size_type>(section) * GATSECLEN; }

File::size_type block_pos(int section, int block) {
  return gat_pos(section) + GAT_SECTION_SIZE + static_cast<File::size_type>(block) * MSG_BLOCK_SIZE;
}

// Reads the blocks of messages from an existing text file, without changing it.
class TextReader {
public:
  explicit TextReader(File& file) : file_(file) {}

  // The blocks of a message, as the BBS would read them. Empty if there are none.
  std::vector<Block> Read(uint32_t stored_as) {
    std::vector<Block> blocks;
    const auto section = static_cast<int>(stored_as / GAT_NUMBER_ELEMENTS);
    if (section >= MAX_SECTIONS) {
      return blocks;
    }
    const auto& gat = LoadGat(section);
    // The chain comes from disk, so stop on a cycle.
    std::vector<bool> seen(GAT_NUMBER_ELEMENTS);
    auto current = static_cast<int>(stored_as % GAT_NUMBER_ELEMENTS);
    while (current > 0 && current < GAT_NUMBER_ELEMENTS && !seen[current]) {
      seen[current] = true;
      Block b{};
      file_.Seek(block_pos(section, current), File::Whence::begin);
      if (file_.Read(b.data(), MSG_BLOCK_SIZE) <= 0) {
        break;
      }
      blocks.push_back(b);
      current = gat[current];
    }
    return blocks;
  }

private:
  const Gat& LoadGat(int section) {
    if (const auto it = gats_.find(section); it != gats_.end()) {
      return it->second;
    }
    Gat gat(GAT_NUMBER_ELEMENTS);
    file_.Seek(gat_pos(section), File::Whence::begin);
    file_.Read(gat.data(), GAT_SECTION_SIZE);
    return gats_.emplace(section, std::move(gat)).first->second;
  }

  File& file_;
  std::map<int, Gat> gats_;
};

// Writes messages to a new text file.
class TextWriter {
public:
  explicit TextWriter(File& file) : file_(file) {}

  // Returns the stored_as of the message, or nullopt if it can't be written.
  std::optional<uint32_t> Write(const std::vector<Block>& blocks) {
    // All of a message's blocks must be in one section.
    const auto num_blocks = static_cast<int>(blocks.size());
    auto section = 0;
    while (section < static_cast<int>(sections_.size()) &&
           sections_[section].next + num_blocks > GAT_NUMBER_ELEMENTS) {
      ++section;
    }
    if (section == MAX_SECTIONS) {
      return std::nullopt;
    }
    if (section == static_cast<int>(sections_.size())) {
      sections_.emplace_back();
    }
    auto& s = sections_[section];
    const auto first = s.next;
    for (const auto& b : blocks) {
      file_.Seek(block_pos(section, s.next), File::Whence::begin);
      if (file_.Write(b.data(), MSG_BLOCK_SIZE) != MSG_BLOCK_SIZE) {
        return std::nullopt;
      }
      s.gat[s.next] = static_cast<gati_t>(s.next + 1);
      ++s.next;
    }
    s.gat[s.next - 1] = LAST_BLOCK;
    return static_cast<uint32_t>(section * GAT_NUMBER_ELEMENTS + first);
  }

  // Writes the tables of which blocks are used. Call this last.
  bool Finish() {
    if (sections_.empty()) {
      sections_.emplace_back();
    }
    for (auto i = 0; i < static_cast<int>(sections_.size()); i++) {
      file_.Seek(gat_pos(i), File::Whence::begin);
      if (file_.Write(sections_[i].gat.data(), GAT_SECTION_SIZE) != GAT_SECTION_SIZE) {
        return false;
      }
    }
    return true;
  }

private:
  struct Section {
    Gat gat = Gat(GAT_NUMBER_ELEMENTS);
    // The next free block. Block 0 isn't used.
    int next{1};
  };

  File& file_;
  std::vector<Section> sections_;
};

// Used to notice if something else changes a file while it's being packed.
struct FileState {
  explicit FileState(const std::filesystem::path& path)
      : size(std::filesystem::file_size(path, ec)),
        time(std::filesystem::last_write_time(path, ec)) {}
  bool operator==(const FileState& o) const { return size == o.size && time == o.time; }

  std::error_code ec;
  uintmax_t size;
  std::filesystem::file_time_type time;
};

std::filesystem::path with_suffix(std::filesystem::path path, const std::string& suffix) {
  path += suffix;
  return path;
}

// Replaces both files, or neither.
bool replace_files(const std::filesystem::path& data_path, const std::filesystem::path& new_data,
                   const std::filesystem::path& text_path, const std::filesystem::path& new_text) {
  const auto old_text = with_suffix(text_path, ".old");
  if (!File::Rename(text_path, old_text)) {
    return false;
  }
  if (File::Rename(new_text, text_path)) {
    if (File::Rename(new_data, data_path)) {
      File::Remove(old_text);
      return true;
    }
  }
  // This also replaces the new text, if it's already there.
  if (!File::Rename(old_text, text_path)) {
    LOG(ERROR) << "Unable to put back " << text_path << "; it's now named " << old_text;
  }
  return false;
}

/**
 * Packs a text file and updates the records that point to it. RECORD is mailrec or postrec, and
 * get_records returns the indexes of the records in use.
 */
template <typename RECORD, typename F>
std::expected<pack_result_t, std::string>
pack_type2(const std::filesystem::path& data_path, const std::filesystem::path& text_path,
           bool backup, int max_backups, F get_records) {
  for (const auto& path : {data_path, text_path}) {
    if (!File::Exists(path)) {
      return std::unexpected(fmt::format("{} does not exist.", path.string()));
    }
  }
  const FileState data_state(data_path);
  const FileState text_state(text_path);
  const auto new_data_path = with_suffix(data_path, ".new");
  const auto new_text_path = with_suffix(text_path, ".new");
  auto cleanup = finally([&] {
    File::Remove(new_data_path);
    File::Remove(new_text_path);
  });

  pack_result_t result{};
  {
    File data_file(data_path);
    File text_file(text_path);
    for (auto* f : {&data_file, &text_file}) {
      if (!f->Open(File::modeBinary | File::modeReadOnly)) {
        return std::unexpected(fmt::format("Unable to open {}.", f->path().string()));
      }
    }
    // Read the whole file, so anything that isn't a record in use is kept as it is.
    std::vector<char> data(data_file.length());
    if (data_file.Read(data.data(), data.size()) != static_cast<File::size_type>(data.size())) {
      return std::unexpected(fmt::format("Unable to read {}.", data_path.string()));
    }
    std::vector<RECORD> records(data.size() / sizeof(RECORD));
    memcpy(records.data(), data.data(), records.size() * sizeof(RECORD));

    File new_data_file(new_data_path);
    File new_text_file(new_text_path);
    for (auto* f : {&new_data_file, &new_text_file}) {
      if (!f->Open(File::modeBinary | File::modeCreateFile | File::modeTruncate |
                   File::modeReadWrite)) {
        return std::unexpected(fmt::format("Unable to create {}.", f->path().string()));
      }
    }

    TextReader reader(text_file);
    TextWriter writer(new_text_file);
    // Where each message's text was, and is now. Mail can share text.
    std::map<uint32_t, uint32_t> moved;
    for (const auto i : get_records(records)) {
      auto& msg = records[i].msg;
      if (msg.storage_type != STORAGE_TYPE) {
        continue;
      }
      const uint32_t old_stored_as = msg.stored_as;
      auto it = moved.find(old_stored_as);
      if (it == moved.end()) {
        // Block 0 is never used, so 0 is a message with no text.
        uint32_t new_stored_as = 0;
        if (const auto blocks = reader.Read(old_stored_as); !blocks.empty()) {
          const auto o = writer.Write(blocks);
          if (!o) {
            return std::unexpected(fmt::format("Unable to write {}.", new_text_path.string()));
          }
          new_stored_as = o.value();
        }
        it = moved.emplace(old_stored_as, new_stored_as).first;
      }
      msg.stored_as = it->second;
      ++(it->second == 0 ? result.num_missing_text : result.num_messages);
    }
    memcpy(data.data(), records.data(), records.size() * sizeof(RECORD));
    if (!writer.Finish()) {
      return std::unexpected(fmt::format("Unable to write {}.", new_text_path.string()));
    }
    if (new_data_file.Write(data.data(), data.size()) !=
        static_cast<File::size_type>(data.size())) {
      return std::unexpected(fmt::format("Unable to write {}.", new_data_path.string()));
    }
    result.old_size = text_file.length();
    result.new_size = new_text_file.length();
  }

  if (backup) {
    for (const auto& path : {data_path, text_path}) {
      if (!backup_file(path, max_backups)) {
        return std::unexpected(fmt::format("Unable to back up {}.", path.string()));
      }
    }
  }
  if (FileState(data_path) != data_state || FileState(text_path) != text_state) {
    return std::unexpected("The files changed while they were being packed. Make sure the BBS and "
                           "network programs aren't running.");
  }
  if (!replace_files(data_path, new_data_path, text_path, new_text_path)) {
    return std::unexpected(fmt::format("Unable to replace {} and {}.", data_path.string(),
                                       text_path.string()));
  }
  return result;
}

} // namespace

std::expected<pack_result_t, std::string> pack_email(const Config& config, bool backup) {
  return pack_type2<mailrec>(FilePath(config.datadir(), EMAIL_DAT),
                             FilePath(config.msgsdir(), EMAIL_DAT), backup, config.max_backups(),
                             [](const std::vector<mailrec>& records) {
                               std::vector<size_t> result;
                               for (size_t i = 0; i < records.size(); i++) {
                                 // Deleted mail isn't to anyone.
                                 if (records[i].tosys != 0 || records[i].touser != 0) {
                                   result.push_back(i);
                                 }
                               }
                               return result;
                             });
}

std::expected<pack_result_t, std::string> pack_sub(const Config& config,
                                                   const std::string& filename, bool backup) {
  static_assert(sizeof(subfile_header_t) == sizeof(postrec));
  return pack_type2<postrec>(FilePath(config.datadir(), StrCat(filename, ".sub")),
                             FilePath(config.msgsdir(), StrCat(filename, ".dat")), backup,
                             config.max_backups(), [](const std::vector<postrec>& records) {
                               std::vector<size_t> result;
                               if (records.empty()) {
                                 return result;
                               }
                               // The first record is the header, which has the number of posts.
                               subfile_header_t header{};
                               memcpy(&header, records.data(), sizeof(header));
                               const auto num_posts = std::min<size_t>(header.active_message_count,
                                                                       records.size() - 1);
                               for (size_t i = 1; i <= num_posts; i++) {
                                 result.push_back(i);
                               }
                               return result;
                             });
}

} // namespace wwiv::sdk::msgapi
