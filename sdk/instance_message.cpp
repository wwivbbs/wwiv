/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */ 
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
#include "sdk/instance_message.h"

#include "cereal/archives/json.hpp"
#include "core/cereal_utils.h"
#include "core/file.h"
#include "core/findfiles.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "fmt/format.h"

#include <algorithm>
#include <atomic>
#include <cereal/specialize.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::strings;

// We want to override how we store some enums as a string, not int.
// This has to be in the global namespace.
CEREAL_SPECIALIZE_FOR_ALL_ARCHIVES(wwiv::sdk::instance_message_type_t, specialization::non_member_load_save_minimal);

namespace cereal {

template <class Archive>
std::string save_minimal(Archive const&, const wwiv::sdk::instance_message_type_t& t) {
  return to_enum_string<wwiv::sdk::instance_message_type_t>(t, {"user", "system", "chat"});
}
template <class Archive>
void load_minimal(Archive const&, wwiv::sdk::instance_message_type_t& t, const std::string& s) {
  t = from_enum_string<wwiv::sdk::instance_message_type_t>(s, {"user", "system", "chat"});
}

template <class Archive> void serialize(Archive& ar, wwiv::sdk::instance_message_t& n) {
  SERIALIZE(n, message_type);
  SERIALIZE(n, from_instance);
  SERIALIZE(n, from_user);
  SERIALIZE(n, dest_inst);
  SERIALIZE(n, daten);
  SERIALIZE(n, message);
}
}

namespace wwiv::sdk {

// A node that isn't reading its messages can have this many waiting.
static constexpr int MAX_WAITING_MESSAGES = 1000;

static constexpr char MESSAGE_FILESPEC[] = "msg*.json";

// Long names, since the order of the messages comes from their filenames, and
// the short ones Windows makes up don't keep it.
static FindFiles find_messages(const std::filesystem::path& dir) {
  return FindFiles(FilePath(dir, MESSAGE_FILESPEC), FindFiles::FindFilesType::files,
                   FindFiles::WinNameType::long_name);
}

// The time in microseconds, or one more than last time if that's not later, so
// that the messages this process sends always have rising numbers.
static int64_t next_message_number() {
  using namespace std::chrono;
  static std::atomic<int64_t> last{0};
  const auto now = duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
  auto prev = last.load();
  int64_t next;
  do {
    next = std::max<int64_t>(now, prev + 1);
  } while (!last.compare_exchange_weak(prev, next));
  return next;
}

bool send_message_to_directory(const std::filesystem::path& dir, const instance_message_t& msg) {
  if (find_messages(dir).size() >= MAX_WAITING_MESSAGES) {
    LOG(WARNING) << "Too many messages waiting in: " << dir;
    return false;
  }
  std::ostringstream ss;
  try {
    auto m = msg;
    cereal::JSONOutputArchive ar(ss);
    serialize(ar, m);
  } catch (const cereal::RapidJSONException& e) {
    LOG(ERROR) << "Caught cereal::RapidJSONException: " << e.what();
    return false;
  }

  // Another node may send a message in the same microsecond, so try again
  // with a later number if the name is taken.
  for (auto i = 0; i < 100; i++) {
    const auto name = fmt::format("{:020}.json", next_message_number());
    // The reader looks for msg*.json, so it can't see the file until it's whole.
    const auto temp = FilePath(dir, StrCat("new", name));
    {
      File file(temp);
      if (!file.Open(File::modeBinary | File::modeReadWrite | File::modeCreateFile |
                         File::modeExclusive,
                     File::shareDenyReadWrite)) {
        continue;
      }
      const auto text = ss.str();
      if (file.Write(text) != static_cast<File::size_type>(text.size())) {
        file.Close();
        File::Remove(temp);
        return false;
      }
    }
    if (File::RenameNoReplace(temp, FilePath(dir, StrCat("msg", name)))) {
      return true;
    }
    File::Remove(temp);
  }
  LOG(ERROR) << "Unable to create a message in: " << dir;
  return false;
}

bool send_instance_message(const Config& config, const instance_message_t& msg) {
  return send_message_to_directory(config.scratch_dir(msg.dest_inst), msg);
}

std::filesystem::path instance_message_filespec(const Config& config, int instance_num) {
  const auto scratch = config.scratch_dir(instance_num);
  return FilePath(scratch, MESSAGE_FILESPEC);
}

bool send_instance_string(const Config& config, instance_message_type_t t, int dest_instance,
    int from_user, int from_instance, const std::string& text) {
  instance_message_t m{};
  m.message_type = t;
  m.dest_inst = dest_instance;
  m.daten = DateTime::now().to_daten_t();
  m.from_instance = from_instance;
  m.from_user = from_user;
  m.message = text;

  return send_instance_message(config, m);
}

std::vector<instance_message_t> read_messages_in_directory(const std::filesystem::path& dir,
                                                           int limit) {
  std::vector<instance_message_t> out;
  auto current = 0;
  for (const auto& f : find_messages(dir)) {
    if (current++ >= limit) {
      VLOG(1) << "Hit limit, ending early";
      break;
    }
    TextFile tf(FilePath(dir, f.name), "rt");
    if (!tf) {
      continue;
    }
    const auto s = tf.ReadFileIntoString();
    std::stringstream ss(s);
    tf.Close();
    if (!File::Remove(tf.full_pathname())) {
      VLOG(1) << "Failed to delete instance message: " << tf.full_pathname();
    }
    instance_message_t msg{};
    try {
      cereal::JSONInputArchive ar(ss);
      serialize(ar, msg);
    } catch (const cereal::Exception& e) {
      LOG(ERROR) << "Exception parsing: " << e.what();
      LOG(ERROR) << "FileName: " << tf.full_pathname();
      LOG(ERROR) << "Text: " << s;
      continue;
    }
    out.emplace_back(std::move(msg));
  }
  return out;
}

std::vector<instance_message_t> read_all_instance_messages(const Config& config, int instance_num,
                                                           int limit) {
  return read_messages_in_directory(config.scratch_dir(instance_num), limit);
}

}
