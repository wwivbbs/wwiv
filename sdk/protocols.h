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
enum class protocol_driver_t : uint8_t { none = 0, ascii, xmodem, xmodem_crc, ymodem, zmodem };

/**
 * A file transfer protocol: one of the BBS's built-in drivers, or an
 * external program run with the command lines.
 */
struct protocol_t {
  std::string description;
  // Which built-in protocol this is: always set on the fixed slots (ASCII
  // ... Zmodem), so a slot keeps its identity even while it runs an
  // external program; none for the other protocols, which are programs.
  protocol_driver_t internal{protocol_driver_t::none};
  // Fixed slots only: run the program in the command lines in place of
  // the built-in driver.
  bool external{false};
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
  // The protocol checks for errors itself (othr_error_correct in the
  // legacy files). WWIV doesn't use it; it's kept for older tools.
  bool error_correcting{false};
  // A BiModem-style protocol that sends and receives at once (othr_bimodem).
  // Also unused by WWIV and kept for older tools.
  bool bimodem{false};
};

/**
 * The built-in driver to run p with, or none to run the program in its
 * command lines.
 */
[[nodiscard]] inline protocol_driver_t active_driver(const protocol_t& p) {
  return p.external ? protocol_driver_t::none : p.internal;
}

/**
 * The BBS's file transfer protocols, in protocols.json.
 *
 * Users pick protocols by number, and save that number (their default, and
 * QWK's), so the numbers are fixed: 1 ASCII, 2 Xmodem, 3 Xmodem-CRC,
 * 4 Ymodem, 5 Batch (adds files to the batch queue; not a protocol_t), 6
 * Zmodem, then the other protocols from 7. The list holds the first five
 * kinds, in that order, then the rest. Each of the first five is either
 * that built-in driver or an external program used in its place.
 *
 * Without protocols.json, the legacy nextern.dat and nintern.dat are read
 * instead. Save writes protocols.json, and rewrites those two from it for
 * older tools. If protocols.json exists but can't be read, the legacy
 * files are used for now, IsInitialized() is false, and Save refuses to
 * write, so a typo in the file can't cost its settings.
 */
class Protocols final {
public:
  // Number of the Batch choice, which isn't in the list.
  static constexpr int kBatch = 5;
  // The fixed slots at the front of the list, in order.
  static constexpr int kNumFixed = 5;
  // Number of the first protocol after the fixed ones.
  static constexpr int kFirstExternal = 7;
  // nextern.dat only has room for this many (older tools read no more).
  static constexpr int kMaxLegacyExternal = 15;

  explicit Protocols(const std::filesystem::path& datadir);
  // Just the built-in protocols.
  Protocols();

  [[nodiscard]] bool IsInitialized() const { return initialized_; }
  [[nodiscard]] std::vector<protocol_t>& protocols() { return protocols_; }
  [[nodiscard]] const std::vector<protocol_t>& protocols() const { return protocols_; }

  /** The protocol with number num, or nullptr (Batch, or no such number). */
  [[nodiscard]] const protocol_t* by_number(int num) const;
  /** The highest protocol number. */
  [[nodiscard]] int max_number() const;
  /** The number of the protocol at position index in protocols(). */
  [[nodiscard]] static int number_of(int index);
  /** The built-in driver fixed slot i (0 to kNumFixed - 1) is for. */
  [[nodiscard]] static protocol_driver_t fixed_driver(int i);
  /** Fixed slot i using its built-in driver. */
  [[nodiscard]] static protocol_t builtin(int i);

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
  bool json_unreadable_{false};
  bool SaveToJSON();
  bool SaveToDat();
  // Puts the fixed slots back if a hand-edited file lost or moved them.
  void ensure_fixed();

  std::filesystem::path datadir_;
  std::vector<protocol_t> protocols_;
  bool initialized_{false};
};

} // namespace wwiv::sdk

#endif
