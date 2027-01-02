/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2026, WWIV Software Services             */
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
#include "sdk/msgapi/sub_file.h"

#include "core/datetime.h"
#include "core/file.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/version.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <vector>

namespace wwiv::sdk::msgapi {

using namespace wwiv::core;
using namespace wwiv::stl;
using namespace wwiv::strings;

static File::Mode file_mode(SubFile::Access access) {
  switch (access) {
  case SubFile::Access::create:
    return File::modeBinary | File::modeReadWrite | File::modeCreateFile;
  case SubFile::Access::write:
    return File::modeBinary | File::modeReadWrite;
  case SubFile::Access::read:
  default:
    return File::modeBinary | File::modeReadOnly;
  }
}

static subfile_header_t new_header(uint16_t num_posts) {
  subfile_header_t h{};
  to_char_array(h.signature, "WWIV\x1A");
  h.revision = 1;
  h.wwiv_version = wwiv_config_version();
  h.daten_created = DateTime::now().to_daten_t();
  h.active_message_count = num_posts;
  return h;
}

static bool is_same_post(const postrec& l, const postrec& r) {
  return l.daten == r.daten && l.qscan == r.qscan && l.ownersys == r.ownersys &&
         l.owneruser == r.owneruser && IsEquals(l.title, r.title);
}

SubFile::SubFile(const std::filesystem::path& path, Access access)
    : file_(path, file_mode(access)) {
  if (access == Access::create && file_ && size() == 0) {
    write_header(new_header(0));
  }
}

File::size_type SubFile::size() { return file_.file().Seek(0, File::Whence::end); }

std::optional<subfile_header_t> SubFile::header() {
  subfile_header_t h{};
  if (!file_ || !file_.Read(0, reinterpret_cast<postrec*>(&h))) {
    return std::nullopt;
  }
  // Don't count posts that aren't in the file. The first record is the header.
  const auto posts_in_file =
      std::max(0, static_cast<int>(size()) / static_cast<int>(sizeof(postrec)) - 1);
  if (h.active_message_count > posts_in_file) {
    LOG(ERROR) << "The header of " << file_.file() << " says it has " << h.active_message_count
               << " posts, but it has " << posts_in_file;
    h.active_message_count = static_cast<uint16_t>(posts_in_file);
  }
  if (strncmp(h.signature, "WWIV\x1A", 5) != 0) {
    return new_header(h.active_message_count);
  }
  return h;
}

bool SubFile::write_header(subfile_header_t h) {
  // Increment the mod_count every time we write the header.
  ++h.mod_count;
  return file_.Write(0, reinterpret_cast<const postrec*>(&h));
}

int SubFile::number_of_posts() {
  const auto h = header();
  return h ? h->active_message_count : 0;
}

std::optional<postrec> SubFile::read(int num) {
  postrec p{};
  if (num < 1 || !file_ || !file_.Read(num, &p)) {
    return std::nullopt;
  }
  return p;
}

bool SubFile::write(int num, const postrec& p) { return num >= 1 && file_ && file_.Write(num, &p); }

bool SubFile::add(const postrec& p) {
  auto h = header();
  if (!h) {
    return false;
  }
  // Write the header last, so that it never counts a post that isn't there.
  ++h->active_message_count;
  return write(h->active_message_count, p) && write_header(*h);
}

bool SubFile::remove(int num) {
  auto h = header();
  if (!h || num < 1 || num > h->active_message_count) {
    return false;
  }
  if (const auto num_after = h->active_message_count - num; num_after > 0) {
    std::vector<postrec> after(num_after);
    if (!file_.Seek(num + 1) || !file_.Read(after.data(), num_after) || !file_.Seek(num) ||
        !file_.WriteVector(after)) {
      return false;
    }
  }
  --h->active_message_count;
  return write_header(*h);
}

bool SubFile::find(int& num, const postrec& p) {
  const auto num_posts = number_of_posts();
  num = std::min(num, num_posts);
  auto cur = read(num);
  if (!cur) {
    return false;
  }
  if (is_same_post(*cur, p)) {
    return true;
  }
  // Posts are in the order of their qscan.
  if (p.qscan < cur->qscan) {
    while (--num > 0) {
      cur = read(num);
      if (!cur) {
        return false;
      }
      if (is_same_post(*cur, p)) {
        return true;
      }
      if (p.qscan >= cur->qscan) {
        return false;
      }
    }
    return false;
  }
  while (++num <= num_posts) {
    cur = read(num);
    if (!cur) {
      return false;
    }
    if (is_same_post(*cur, p)) {
      return true;
    }
    if (p.qscan <= cur->qscan) {
      return false;
    }
  }
  num = num_posts;
  return false;
}

} // namespace wwiv::sdk::msgapi
