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
#ifndef INCLUDED_SDK_PROTOCOLS_H
#define INCLUDED_SDK_PROTOCOLS_H

#include "sdk/chains.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace wwiv::sdk {

/**
 * An external file transfer protocol, or replacement command lines for one
 * of the internal Xmodem, Xmodem-CRC or Ymodem protocols.
 */
struct protocol_t {
  std::string description;
  // Command lines: %1 = com port speed, %2 = port number, %3 = file (or,
  // for batch, the list of files to send), %4 = modem speed, %5 = list of
  // files to receive (batch uploads).
  std::string receive_command;
  std::string send_command;
  std::string receive_batch_command;
  std::string send_batch_command;
  // Exit code the program returns when the transfer worked.
  uint16_t ok_exit_code{0};
  // How the program reaches the caller. none uses the SPAWNOPT[PROT_SINGLE]
  // and SPAWNOPT[PROT_BATCH] settings in wwiv.ini (the only choice before
  // protocols.json); the socket modes run it like a chain in that mode
  // (%Z is the socket), always in binary.
  chain_exec_mode_t exec_mode{chain_exec_mode_t::none};
  // internal_overrides only: use these command lines instead of the
  // internal protocol (each one that's set).
  bool override_internal{false};
  // nextern.dat's other flags. WWIV doesn't use them; they're kept so
  // saving doesn't lose them for older tools.
  bool error_correcting{false};
  bool bimodem{false};
};

/** All of a protocol_t's settings, as protocols.json saves them. */
struct protocols_data_t {
  std::vector<protocol_t> external;
  // Replacements for the internal protocols, in this order. Only one with
  // override_internal set is used, and then only its command lines that
  // are set; the rest still use the internal protocol.
  std::vector<protocol_t> internal_overrides;
};

/**
 * The BBS's file transfer protocols: protocols.json, or, before it exists,
 * the legacy nextern.dat and nintern.dat. Save writes all three, so tools
 * that only read the .dat files keep working.
 */
class Protocols final {
public:
  // Positions in internal_overrides().
  static constexpr int kOverrideXmodem = 0;
  static constexpr int kOverrideXmodemCrc = 1;
  static constexpr int kOverrideYmodem = 2;
  static constexpr int kNumInternalOverrides = 3;
  // nextern.dat only has room for this many (older tools read no more).
  static constexpr int kMaxLegacyExternal = 15;

  explicit Protocols(const std::filesystem::path& datadir);
  Protocols() = default;

  [[nodiscard]] bool IsInitialized() const { return initialized_; }
  [[nodiscard]] std::vector<protocol_t>& external() { return data_.external; }
  [[nodiscard]] const std::vector<protocol_t>& external() const { return data_.external; }
  // Always kNumInternalOverrides long.
  [[nodiscard]] std::vector<protocol_t>& internal_overrides() { return data_.internal_overrides; }
  [[nodiscard]] const std::vector<protocol_t>& internal_overrides() const {
    return data_.internal_overrides;
  }

  bool Load();
  bool Save();

  /**
   * The ExecuteExternalProgram flags to run p with: spawn_option (from
   * wwiv.ini's PROT_SINGLE or PROT_BATCH) for exec_mode none. Otherwise the
   * exec mode's flags and EFLAG_BINARY replace spawn_option's connection
   * flags (COMIO, FOSSIL, NETFOSS, STDIO, the sockets); its others stay.
   */
  [[nodiscard]] static uint32_t exec_flags(const protocol_t& p, uint32_t spawn_option);

private:
  bool LoadFromJSON();
  bool LoadFromDat();
  bool SaveToJSON();
  bool SaveToDat();
  void ensure_internal_overrides();

  std::filesystem::path datadir_;
  protocols_data_t data_;
  bool initialized_{false};
};

} // namespace wwiv::sdk

#endif
