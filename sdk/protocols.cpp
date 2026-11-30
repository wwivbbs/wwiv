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
#include "sdk/protocols.h"

#include "core/datafile.h"
#include "core/file.h"
#include "core/jsonfile.h"
#include "core/log.h"
#include "core/strings.h"
#include "sdk/filenames.h"
#include "sdk/protocols_cereal.h"
#include "sdk/vardec.h"
#include <array>
#include <exception>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::sdk {

namespace {

struct fixed_slot_t {
  protocol_driver_t driver;
  const char* name;
};

// The fixed slots, in list (and number) order: numbers 1-4, then 6.
constexpr std::array<fixed_slot_t, Protocols::kNumFixed> fixed_slots{{
    {protocol_driver_t::ascii, "ASCII"},
    {protocol_driver_t::xmodem, "Xmodem"},
    {protocol_driver_t::xmodem_crc, "Xmodem-CRC"},
    {protocol_driver_t::ymodem, "Ymodem"},
    {protocol_driver_t::zmodem, "Zmodem (Internal)"},
}};

// nintern.dat holds replacements for these slots, in this order.
constexpr std::array<int, 3> legacy_override_slots{1, 2, 3};

protocol_t from_legacy(const newexternalrec& r) {
  protocol_t p{};
  p.description = r.description;
  p.receive_command = r.receivefn;
  p.send_command = r.sendfn;
  p.receive_batch_command = r.receivebatchfn;
  p.send_batch_command = r.sendbatchfn;
  p.ok_exit_code = r.ok1;
  p.error_correcting = r.othr & othr_error_correct;
  p.bimodem = r.othr & othr_bimodem;
  return p;
}

newexternalrec to_legacy(const protocol_t& p) {
  newexternalrec r{};
  to_char_array(r.description, p.description);
  to_char_array(r.receivefn, p.receive_command);
  to_char_array(r.sendfn, p.send_command);
  to_char_array(r.receivebatchfn, p.receive_batch_command);
  to_char_array(r.sendbatchfn, p.send_batch_command);
  r.ok1 = p.ok_exit_code;
  r.othr = (p.error_correcting ? othr_error_correct : 0) | (p.bimodem ? othr_bimodem : 0);
  return r;
}

} // namespace

Protocols::Protocols(const std::filesystem::path& datadir) : datadir_(datadir) {
  initialized_ = Load();
}

Protocols::Protocols() {
  for (auto i = 0; i < kNumFixed; i++) {
    protocols_.push_back(builtin(i));
  }
}

// static
protocol_driver_t Protocols::fixed_driver(int i) { return fixed_slots.at(i).driver; }

// static
protocol_t Protocols::builtin(int i) {
  protocol_t p{};
  p.description = fixed_slots.at(i).name;
  p.internal = fixed_slots.at(i).driver;
  return p;
}

// static
int Protocols::number_of(int index) { return index < kBatch - 1 ? index + 1 : index + 2; }

const protocol_t* Protocols::by_number(int num) const {
  if (num < 1 || num == kBatch) {
    return nullptr;
  }
  const auto index = static_cast<size_t>(num < kBatch ? num - 1 : num - 2);
  return index < protocols_.size() ? &protocols_[index] : nullptr;
}

int Protocols::max_number() const {
  return protocols_.empty() ? 0 : number_of(static_cast<int>(protocols_.size()) - 1);
}

void Protocols::ensure_fixed() {
  for (auto i = 0; i < kNumFixed; i++) {
    // Each fixed slot names its protocol (even when it runs an external
    // program), so a missing one is put back where it belongs and the
    // numbers after it don't move.
    if (i < static_cast<int>(protocols_.size()) && protocols_[i].internal == fixed_driver(i)) {
      continue;
    }
    LOG(WARNING) << "protocols.json: no " << fixed_slots.at(i).name << " in place " << i + 1
                 << "; adding the built-in one";
    protocols_.insert(protocols_.begin() + i, builtin(i));
  }
}

bool Protocols::Load() {
  protocols_.clear();
  json_unreadable_ = false;
  const auto json_path = FilePath(datadir_, PROTOCOLS_JSON);
  if (!File::Exists(json_path)) {
    LoadFromDat();
  } else if (!LoadFromJSON()) {
    // Don't treat it as missing: saving would replace it, and its exec
    // modes and anything nextern.dat can't hold, with the legacy files.
    LOG(ERROR) << "Unable to read " << json_path << "; using " << NEXTERN_DAT
               << " until it's fixed, and not saving over it.";
    json_unreadable_ = true;
    protocols_.clear();
    LoadFromDat();
  }
  ensure_fixed();
  return !json_unreadable_;
}

bool Protocols::LoadFromJSON() {
  try {
    JsonFile json(FilePath(datadir_, PROTOCOLS_JSON), "protocols", protocols_, 1);
    return json.Load();
  } catch (const std::exception& e) {
    LOG(ERROR) << "Error reading " << PROTOCOLS_JSON << ": " << e.what();
    return false;
  }
}

void Protocols::LoadFromDat() {
  for (auto i = 0; i < kNumFixed; i++) {
    protocols_.push_back(builtin(i));
  }

  // An override replaces its internal protocol with the program. One that
  // set only some command lines (say, just Ymodem's batch send) used the
  // internal protocol for the rest; now the slot is external, and the
  // transfers without a command line aren't offered.
  std::vector<newexternalrec> interns;
  if (auto file = DataFile<newexternalrec>(FilePath(datadir_, NINTERN_DAT))) {
    file.ReadVector(interns, static_cast<int>(legacy_override_slots.size()));
  }
  for (size_t i = 0; i < interns.size(); i++) {
    const auto& r = interns[i];
    auto p = from_legacy(r);
    const auto has_command = !p.receive_command.empty() || !p.send_command.empty() ||
                             !p.send_batch_command.empty();
    if ((r.othr & othr_override_internal) && has_command) {
      const auto slot = legacy_override_slots[i];
      p.description = fixed_slots.at(slot).name;
      p.internal = fixed_slots.at(slot).driver;
      p.external = true;
      protocols_[slot] = p;
    }
  }

  std::vector<newexternalrec> externs;
  if (auto file = DataFile<newexternalrec>(FilePath(datadir_, NEXTERN_DAT))) {
    file.ReadVector(externs, kMaxLegacyExternal);
  }
  for (const auto& e : externs) {
    protocols_.emplace_back(from_legacy(e));
  }
}

bool Protocols::Save() {
  if (json_unreadable_) {
    LOG(ERROR) << "Not saving the protocols: " << PROTOCOLS_JSON << " couldn't be read.";
    return false;
  }
  ensure_fixed();
  const auto dat = SaveToDat();
  const auto json = SaveToJSON();
  return dat && json;
}

bool Protocols::SaveToJSON() {
  JsonFile json(FilePath(datadir_, PROTOCOLS_JSON), "protocols", protocols_, 1);
  return json.Save();
}

// Older tools read nextern.dat and nintern.dat; they're rebuilt from the
// list each time. The ASCII and Zmodem slots have no legacy form.
bool Protocols::SaveToDat() {
  std::vector<newexternalrec> externs;
  for (auto i = kNumFixed; i < static_cast<int>(protocols_.size()); i++) {
    if (static_cast<int>(externs.size()) >= kMaxLegacyExternal) {
      LOG(WARNING) << "Only the first " << kMaxLegacyExternal << " protocols fit in "
                   << NEXTERN_DAT;
      break;
    }
    externs.emplace_back(to_legacy(protocols_[i]));
  }
  bool ok;
  {
    DataFile<newexternalrec> file(FilePath(datadir_, NEXTERN_DAT),
                                  File::modeBinary | File::modeReadWrite | File::modeCreateFile |
                                      File::modeTruncate);
    ok = file && file.WriteVector(externs);
  }

  std::vector<newexternalrec> interns;
  auto any = false;
  for (const auto slot : legacy_override_slots) {
    newexternalrec r{};
    if (const auto& p = protocols_.at(slot); p.external) {
      r = to_legacy(p);
      r.othr |= othr_override_internal;
      any = true;
    }
    interns.push_back(r);
  }
  const auto intern_path = FilePath(datadir_, NINTERN_DAT);
  if (!any) {
    File::Remove(intern_path);
    return ok;
  }
  DataFile<newexternalrec> file(intern_path, File::modeBinary | File::modeReadWrite |
                                                 File::modeCreateFile | File::modeTruncate);
  return ok && file && file.WriteVector(interns);
}

// static
uint32_t Protocols::exec_flags(const protocol_t& p, uint32_t spawn_option) {
  if (p.exec_mode == chain_exec_mode_t::none) {
    return spawn_option;
  }
  // The exec mode replaces only how the program reaches the caller; the
  // rest of the spawn option (NOHUP, NOSCRIPT, TEMP_DIR, ...) still applies.
  static constexpr uint32_t connection_flags = EFLAG_COMIO | EFLAG_SYNC_FOSSIL | EFLAG_NETFOSS |
                                               EFLAG_STDIO | EFLAG_LISTEN_SOCK | EFLAG_UNIX_SOCK |
                                               EFLAG_WWIVFOSS;
  return (spawn_option & ~connection_flags) | Chains::to_exec_flags(p.exec_mode) | EFLAG_BINARY;
}

} // namespace wwiv::sdk
