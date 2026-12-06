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
#include "sdk/filenames.h"
#include "sdk/protocols_cereal.h"
#include "sdk/vardec.h"
#include <algorithm>
#include <array>
#include <exception>
#include <vector>

using namespace wwiv::core;

namespace wwiv::sdk {

namespace {

struct fixed_t {
  int number;
  protocol_driver_t driver;
  const char* name;
};

constexpr std::array<fixed_t, 4> fixed_protocols{{
    {1, protocol_driver_t::ascii, "ASCII"},
    {3, protocol_driver_t::xmodem_crc, "Xmodem-CRC"},
    {4, protocol_driver_t::ymodem, "Ymodem"},
    {6, protocol_driver_t::zmodem, "Zmodem (Internal)"},
}};

const fixed_t* find_fixed(int num) {
  for (const auto& f : fixed_protocols) {
    if (f.number == num) {
      return &f;
    }
  }
  return nullptr;
}

// nintern.dat holds replacements for Xmodem, Xmodem-CRC and Ymodem, in that
// order: their protocol numbers.
constexpr std::array<int, 3> legacy_override_numbers{2, 3, 4};

protocol_t from_legacy(const newexternalrec& r) {
  protocol_t p{};
  p.description = r.description;
  p.receive_command = r.receivefn;
  p.send_command = r.sendfn;
  p.receive_batch_command = r.receivebatchfn;
  p.send_batch_command = r.sendbatchfn;
  p.ok_exit_code = r.ok1;
  return p;
}

} // namespace

Protocols::Protocols(const std::filesystem::path& datadir) : datadir_(datadir) { Load(); }

Protocols::Protocols() { normalize(); }

// static
bool Protocols::is_fixed(int num) { return find_fixed(num) != nullptr; }

// static
protocol_t Protocols::builtin(int num) {
  const auto& f = *find_fixed(num);
  protocol_t p{};
  p.number = f.number;
  p.description = f.name;
  p.driver = f.driver;
  return p;
}

const protocol_t* Protocols::by_number(int num) const {
  for (const auto& p : protocols_) {
    if (p.number == num) {
      return &p;
    }
  }
  return nullptr;
}

int Protocols::max_number() const { return protocols_.empty() ? 0 : protocols_.back().number; }

int Protocols::next_number() const { return std::max(kFirstExternal, max_number() + 1); }

void Protocols::normalize() {
  std::vector<protocol_t> kept;
  for (auto& p : protocols_) {
    const auto* fixed = find_fixed(p.number);
    if (p.number < 1 || p.number == kBatch ||
        std::ranges::any_of(kept, [&](const auto& k) { return k.number == p.number; })) {
      LOG(WARNING) << "protocols.json: dropping '" << p.description << "': number " << p.number
                   << " is taken or not allowed";
      continue;
    }
    if (p.driver != protocol_driver_t::none && (!fixed || p.driver != fixed->driver)) {
      LOG(WARNING) << "protocols.json: protocol " << p.number
                   << " can't use that built-in driver; running its command lines";
      p.driver = protocol_driver_t::none;
    }
    if (fixed) {
      p.description = fixed->name;
    }
    kept.push_back(std::move(p));
  }
  for (const auto& f : fixed_protocols) {
    if (!std::ranges::any_of(kept, [&](const auto& k) { return k.number == f.number; })) {
      kept.push_back(builtin(f.number));
    }
  }
  std::ranges::sort(kept, {}, &protocol_t::number);
  protocols_ = std::move(kept);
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
  normalize();
  return !json_unreadable_;
}

bool Protocols::LoadFromJSON() {
  try {
    JsonFile json(FilePath(datadir_, PROTOCOLS_JSON), "protocols", protocols_, 2);
    return json.Load();
  } catch (const std::exception& e) {
    LOG(ERROR) << "Error reading " << PROTOCOLS_JSON << ": " << e.what();
    return false;
  }
}

// Imports the legacy files, which protocols.json replaces.
void Protocols::LoadFromDat() {
  // An override replaces its internal protocol with the program. One that
  // set only some command lines (say, just Ymodem's batch send) used the
  // internal protocol for the rest; now it's the program, and the
  // transfers without a command line aren't offered.
  std::vector<newexternalrec> interns;
  if (auto file = DataFile<newexternalrec>(FilePath(datadir_, NINTERN_DAT))) {
    file.ReadVector(interns, static_cast<int>(legacy_override_numbers.size()));
  }
  for (size_t i = 0; i < interns.size(); i++) {
    const auto& r = interns[i];
    auto p = from_legacy(r);
    const auto has_command = !p.receive_command.empty() || !p.send_command.empty() ||
                             !p.send_batch_command.empty();
    if ((r.othr & othr_override_internal) && has_command) {
      p.number = legacy_override_numbers[i];
      if (!is_fixed(p.number)) {
        // There's no built-in Xmodem any more, only the program.
        p.description = "Xmodem";
      }
      protocols_.push_back(p);
    }
  }

  std::vector<newexternalrec> externs;
  if (auto file = DataFile<newexternalrec>(FilePath(datadir_, NEXTERN_DAT))) {
    file.ReadVector(externs);
  }
  auto num = kFirstExternal;
  for (const auto& e : externs) {
    auto p = from_legacy(e);
    p.number = num++;
    protocols_.push_back(p);
  }
}

bool Protocols::Save() {
  if (json_unreadable_) {
    LOG(ERROR) << "Not saving the protocols: " << PROTOCOLS_JSON << " couldn't be read.";
    return false;
  }
  normalize();
  JsonFile json(FilePath(datadir_, PROTOCOLS_JSON), "protocols", protocols_, 2);
  return json.Save();
}

// static
uint32_t Protocols::exec_flags(const protocol_t& p, uint32_t spawn_option) {
  if (p.exec_mode == chain_exec_mode_t::none) {
    return spawn_option;
  }
  // The exec mode replaces only how the program reaches the caller; the
  // rest of the spawn option (NOHUP, NOSCRIPT, TEMP_DIR, ...) still applies.
  return (spawn_option & ~EFLAG_CONNECTION_MASK) | Chains::to_exec_flags(p.exec_mode) | EFLAG_BINARY;
}

} // namespace wwiv::sdk
