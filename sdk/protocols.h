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

// The transfer code built into the BBS. Saved by name in protocols.json;
// keep the list in protocols_cereal.h in sync.
enum class protocol_driver_t : uint8_t { none = 0, ascii, xmodem_crc, ymodem, zmodem };

/**
 * A file transfer protocol: one of the BBS's built-in drivers, or an
 * external program run with the command lines.
 */
struct protocol_t {
  // The number users pick it by, and save (their default, and QWK's).
  int number{0};
  std::string description;
  // The built-in driver it runs, or none to run the command lines. Only
  // the fixed protocols (see Protocols::is_fixed) have a driver, and only
  // their own.
  protocol_driver_t driver{protocol_driver_t::none};
  // Command lines: %1 = com port speed, %2 = port number, %3 = file (or,
  // for batch, the list of files to send), %4 = modem speed, %5 = list of
  // files to receive (batch uploads). One left empty isn't offered.
  std::string receive_command;
  std::string send_command;
  std::string receive_batch_command;
  std::string send_batch_command;
  // Exit code the program returns when a send worked.
  uint16_t ok_exit_code{0};
  // How the program reaches the caller. none uses the SPAWNOPT[PROT_SINGLE]
  // and SPAWNOPT[PROT_BATCH] settings in wwiv.ini; the socket modes run it
  // like a chain in that mode (%Z is the socket), always in binary.
  chain_exec_mode_t exec_mode{chain_exec_mode_t::none};
};

/**
 * The BBS's file transfer protocols, in protocols.json, sorted by number.
 *
 * Users save protocol numbers, so a protocol keeps its number. The fixed
 * ones are always there: 1 ASCII, 3 Xmodem-CRC, 4 Ymodem and 6 Zmodem,
 * each either its built-in driver or an external program used in its
 * place. 5 is Batch (adds files to the batch queue; not a protocol_t).
 * Protocols added later are numbered from kFirstExternal.
 *
 * Without protocols.json, the legacy nextern.dat and nintern.dat are
 * imported. If protocols.json exists but can't be read, the legacy files
 * are used for now, IsInitialized() is false, and Save refuses to write,
 * so a typo in the file can't cost its settings.
 */
class Protocols final {
public:
  // Number of the Batch choice, which isn't in the list.
  static constexpr int kBatch = 5;
  // Number of the first protocol after the fixed ones.
  static constexpr int kFirstExternal = 7;

  explicit Protocols(const std::filesystem::path& datadir);
  // Just the built-in protocols.
  Protocols();

  [[nodiscard]] bool IsInitialized() const { return !json_unreadable_; }
  [[nodiscard]] std::vector<protocol_t>& protocols() { return protocols_; }
  [[nodiscard]] const std::vector<protocol_t>& protocols() const { return protocols_; }

  /** The protocol with number num, or nullptr (Batch, or no such number). */
  [[nodiscard]] const protocol_t* by_number(int num) const;
  /** The highest protocol number. */
  [[nodiscard]] int max_number() const;
  /** The number to give a protocol added now. */
  [[nodiscard]] int next_number() const;
  /** num is one of the fixed protocols, which can't be removed. */
  [[nodiscard]] static bool is_fixed(int num);
  /** Fixed protocol num using its built-in driver. */
  [[nodiscard]] static protocol_t builtin(int num);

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
  void LoadFromDat();
  // Drops entries a hand-edited file numbered wrongly, puts back missing
  // fixed protocols, and sorts by number.
  void normalize();

  std::filesystem::path datadir_;
  std::vector<protocol_t> protocols_;
  bool json_unreadable_{false};
};

} // namespace wwiv::sdk

#endif
