/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2026, WWIV Software Services                  */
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
#ifndef INCLUDED_WWIVD_NODE_PROCESS_H
#define INCLUDED_WWIVD_NODE_PROCESS_H

#include <cstdint>
#include <optional>
#include <string>

namespace wwiv::wwivd {

/**
 * A node's process, as recorded in its nodeinuse.N file, so a wwivd started
 * later can tell whether the node is still in use.
 */
struct node_process_t {
  int pid{0};
  /**
   * When it started, in the platform's own units, to tell it from a later
   * process that got the same pid. 0 when the platform can't say.
   */
  std::uint64_t start_time{0};
  /**
   * Which boot it's from (Linux's boot_id), since start times count from
   * boot and pids are handed out again after a reboot. Empty if unknown.
   */
  std::string boot_id;
};

/** The text of a nodeinuse.N file: who made it, for whom, and (once known) the node's process. */
[[nodiscard]] std::string NodeSemaphoreText(const std::string& wwivd_pid,
                                            const std::string& remote_peer,
                                            const std::optional<node_process_t>& process);

/** The node's process from a nodeinuse.N file's text, or nullopt if it has none. */
[[nodiscard]] std::optional<node_process_t> ParseNodeSemaphoreText(const std::string& text);

// Per platform, in wwivd_{unix,win,os2}.cpp.

/** pid's process with its start time, or nullopt if it isn't running (or this can't tell). */
[[nodiscard]] std::optional<node_process_t> IdentifyProcess(int pid);

/**
 * True while the node's process, or anything it started, is still running.
 * On Unix that includes its process group, which outlives the shell when a
 * BBS or door it started is still going.
 *
 * A pid alone isn't trusted: without a start time (so on Unix other than
 * Linux, or when /proc can't be read) this is false, so a node is never
 * kept by some later process that got the same pid. Always false on Windows
 * and OS/2.
 */
[[nodiscard]] bool NodeProcessRunning(const node_process_t& process);

} // namespace wwiv::wwivd

#endif
