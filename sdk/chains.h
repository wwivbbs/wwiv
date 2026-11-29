/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*                Copyright (C)2019, WWIV Software Services               */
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
#ifndef INCLUDED_SDK_CHAINS_H
#define INCLUDED_SDK_CHAINS_H

#include "core/stl.h"
#include "core/wwivport.h"
#include "sdk/config.h"
#include <initializer_list>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace wwiv::sdk {

// Saved by name in chains.json; keep the lists in chains_cereal.h in sync.
// The legacy chains.dat has no bits for the socket modes.
enum class chain_exec_mode_t : uint8_t {
  none = 0,
  dos,
  fossil,
  stdio,
  netfoss,
  sock_port,
  sock_unix,
  // Listening TCP socket (like sock_port) speaking WWIVFOSS's in-band line
  // control framing (WWIVFOSS -E) with heartbeats (WWIVFOSS -H<n>).
  sock_wwivfoss
};
enum class chain_exec_dir_t : uint8_t { bbs = 0, temp };

// NetFoss isn't bundled with WWIV (antivirus programs flag it, #1664), and
// pcmicro.com, its home, is offline. kNetFossZipUrl is the copy of
// NETF125.ZIP kept in the WWIV source tree (doors/netfoss, which isn't
// packaged). kNetFossDocsUrl says how to install it.
inline constexpr char kNetFossZipUrl[] =
    "https://github.com/wwivbbs/wwiv/raw/main/doors/netfoss/NETF125.ZIP";
inline constexpr char kNetFossDocsUrl[] = "https://docs.wwivbbs.org/en/latest/chains/nf/";

chain_exec_mode_t& operator++(chain_exec_mode_t&);
chain_exec_mode_t operator++(chain_exec_mode_t&, int);
chain_exec_dir_t& operator++(chain_exec_dir_t&);
chain_exec_dir_t operator++(chain_exec_dir_t&, int);

// DATA FOR OTHER PROGRAMS AVAILABLE (5.5 format)
struct chain_55_t {
  std::string filename;
  std::string description;
  chain_exec_mode_t exec_mode{chain_exec_mode_t::none};
  chain_exec_dir_t dir{chain_exec_dir_t::bbs};
  bool ansi{false};
  bool local_only{false};
  bool multi_user{false};

  uint8_t sl{0};
  // AR restriction
  uint16_t ar{0};
  // who registered
  std::set<int16_t> regby;
  // number of runs
  uint16_t usage{0};
  // minimum age necessary
  uint8_t minage{0};
  // maximum age allowed
  uint8_t maxage{0};
};

// 5.6 format chain record.
struct chain_t {
  // command to execute
  std::string filename;
  // description of the chain
  std::string description;
  // ACS expression for accessing chain.
  std::string acs;
  chain_exec_mode_t exec_mode{chain_exec_mode_t::none};
  chain_exec_dir_t dir{chain_exec_dir_t::bbs};
  bool ansi{false};
  bool local_only{false};
  bool multi_user{false};
  bool local_console_cp437{false};
  // Pass data through unchanged (EFLAG_BINARY), as file transfer programs
  // need. In the socket modes the caller's input keeps its NUL bytes; in
  // STDIO mode (Unix) the program's output isn't given CR LF line endings.
  // The other modes ignore it.
  bool binary{false};

  // who registered
  std::set<int16_t> regby;
  // number of runs
  uint16_t usage{0};
  // pause flag
  bool pause{false};
};

class Chains final {
public:
  typedef ssize_t size_type;
  typedef chain_t& reference;
  typedef const chain_t& const_reference;
  static const size_type npos = -1;
  explicit Chains(const Config& config);
  explicit Chains(const std::filesystem::path& datadir);
  // [[ VisibleForTesting ]]
  explicit Chains(std::initializer_list<chain_t> l) : chains_(l) {}
  Chains() = default;
  ~Chains();

  [[nodiscard]] bool IsInitialized() const { return initialized_; }
  [[nodiscard]] const std::vector<chain_t>& chains() const { return chains_; }
  [[nodiscard]] const chain_t& at(size_type num) const { return wwiv::stl::at(chains_, static_cast<std::size_t>(num)); }
  [[nodiscard]] chain_t& at(size_type num) { return wwiv::stl::at(chains_, static_cast<std::size_t>(num)); }
  [[nodiscard]] size_type size() const { return stl::size_int(chains_); }

  bool insert(size_type n, chain_t r);
  bool erase(size_type n);
  bool Load();
  bool Save();

  [[nodiscard]] static uint16_t to_ansir(const chain_t& c);
  /** Whether chain_t::binary does anything in exec mode m. */
  [[nodiscard]] static bool binary_applies(chain_exec_mode_t m);
    [[nodiscard]] static uint32_t to_exec_flags(const chain_t& c);
    [[nodiscard]] static uint32_t to_exec_flags(chain_exec_mode_t m);


  /**
   * Is at least one chain registered or sponsored by someone?  If so return
   * true, false otherwise.
   */
  [[nodiscard]] bool HasRegisteredChains() const;

  /** 
   * Increments usage of chain number "num" by one.
   */
  void increment_chain_usage(int num);

private:
  bool LoadFromJSON();
  bool LoadFromDat();
  bool SaveToJSON();
  bool SaveToDat();

  bool initialized_{false};
  std::filesystem::path datadir_;
  std::vector<chain_t> chains_;
};

} // namespace

#endif
