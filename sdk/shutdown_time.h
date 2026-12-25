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
#ifndef INCLUDED_SDK_SHUTDOWN_TIME_H
#define INCLUDED_SDK_SHUTDOWN_TIME_H

#include "sdk/config.h"
#include <chrono>
#include <filesystem>
#include <optional>

namespace wwiv::sdk {

/**
 * The file in a node's scratch directory that tells its BBS when the system
 * shuts down. wwivd writes it, and the BBS (bbs/shutdown_warning.h) takes it.
 */
constexpr char SHUTDOWN_WWIV[] = "shutdown.wwiv";

/** Tells the BBS on node that the system shuts down at when. */
bool WriteShutdownTime(const Config& config, int node, std::chrono::system_clock::time_point when);

/** Removes what WriteShutdownTime wrote, if the BBS hasn't taken it. */
void RemoveShutdownTime(const Config& config, int node);

/** Reads and removes the shutdown time in scratch_dir. nullopt if there is none. */
[[nodiscard]] std::optional<std::chrono::system_clock::time_point>
TakeShutdownTime(const std::filesystem::path& scratch_dir);

} // namespace wwiv::sdk

#endif
