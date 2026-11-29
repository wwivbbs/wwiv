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
#include <vector>

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::sdk {

static protocol_t from_legacy(const newexternalrec& r) {
  protocol_t p{};
  p.description = r.description;
  p.receive_command = r.receivefn;
  p.send_command = r.sendfn;
  p.receive_batch_command = r.receivebatchfn;
  p.send_batch_command = r.sendbatchfn;
  p.ok_exit_code = r.ok1;
  return p;
}

static newexternalrec to_legacy(const protocol_t& p) {
  newexternalrec r{};
  to_char_array(r.description, p.description);
  to_char_array(r.receivefn, p.receive_command);
  to_char_array(r.sendfn, p.send_command);
  to_char_array(r.receivebatchfn, p.receive_batch_command);
  to_char_array(r.sendbatchfn, p.send_batch_command);
  r.ok1 = p.ok_exit_code;
  return r;
}

static bool has_command(const protocol_t& p) {
  return !p.receive_command.empty() || !p.send_command.empty() ||
         !p.receive_batch_command.empty() || !p.send_batch_command.empty();
}

Protocols::Protocols(const std::filesystem::path& datadir) : datadir_(datadir) {
  initialized_ = Load();
}

void Protocols::ensure_internal_overrides() {
  data_.internal_overrides.resize(kNumInternalOverrides);
}

bool Protocols::Load() {
  data_ = {};
  // No protocol files at all is fine: no external protocols.
  const auto ok = LoadFromJSON() || LoadFromDat();
  ensure_internal_overrides();
  return ok;
}

bool Protocols::LoadFromJSON() {
  JsonFile json(FilePath(datadir_, PROTOCOLS_JSON), "protocols", data_, 1);
  if (json.Load()) {
    return true;
  }
  data_ = {};
  return false;
}

bool Protocols::LoadFromDat() {
  std::vector<newexternalrec> externs;
  if (auto file = DataFile<newexternalrec>(FilePath(datadir_, NEXTERN_DAT))) {
    file.ReadVector(externs, kMaxLegacyExternal);
  }
  for (const auto& e : externs) {
    data_.external.emplace_back(from_legacy(e));
  }

  std::vector<newexternalrec> interns;
  if (auto file = DataFile<newexternalrec>(FilePath(datadir_, NINTERN_DAT))) {
    file.ReadVector(interns, kNumInternalOverrides);
  }
  for (const auto& i : interns) {
    // Without the flag, the BBS ignored the record's command lines.
    data_.internal_overrides.emplace_back(i.othr & othr_override_internal ? from_legacy(i)
                                                                         : protocol_t{});
  }
  return true;
}

bool Protocols::Save() {
  ensure_internal_overrides();
  const auto dat = SaveToDat();
  const auto json = SaveToJSON();
  return dat && json;
}

bool Protocols::SaveToJSON() {
  JsonFile json(FilePath(datadir_, PROTOCOLS_JSON), "protocols", data_, 1);
  return json.Save();
}

bool Protocols::SaveToDat() {
  std::vector<newexternalrec> externs;
  for (const auto& p : data_.external) {
    if (static_cast<int>(externs.size()) >= kMaxLegacyExternal) {
      LOG(WARNING) << "Only the first " << kMaxLegacyExternal << " protocols fit in "
                   << NEXTERN_DAT;
      break;
    }
    externs.emplace_back(to_legacy(p));
  }
  bool ok;
  {
    DataFile<newexternalrec> file(FilePath(datadir_, NEXTERN_DAT),
                                  File::modeBinary | File::modeReadWrite | File::modeCreateFile |
                                      File::modeTruncate);
    ok = file && file.WriteVector(externs);
  }

  std::vector<newexternalrec> interns;
  auto any_override = false;
  for (const auto& p : data_.internal_overrides) {
    auto r = to_legacy(p);
    if (has_command(p)) {
      r.othr |= othr_override_internal;
      any_override = true;
    }
    interns.emplace_back(r);
  }
  const auto intern_path = FilePath(datadir_, NINTERN_DAT);
  if (!any_override) {
    // As wwivconfig has always done: no nintern.dat without an override.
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
  return Chains::to_exec_flags(p.exec_mode) | EFLAG_BINARY;
}

} // namespace wwiv::sdk
