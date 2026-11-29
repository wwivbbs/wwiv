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
#include "wwivd/node_process.h"

#include "core/strings.h"
#include "fmt/format.h"
#include <charconv>
#include <string>
#include <string_view>

using namespace wwiv::strings;

namespace wwiv::wwivd {

static constexpr char kNodePid[] = "node pid: ";
static constexpr char kNodeStarted[] = "node started: ";
static constexpr char kNodeBoot[] = "node boot: ";

std::string NodeSemaphoreText(const std::string& wwivd_pid, const std::string& remote_peer,
                              const std::optional<node_process_t>& process) {
  auto text = fmt::format("Created by pid: {}\nremote peer: {}\n", wwivd_pid, remote_peer);
  if (process) {
    text += fmt::format("{}{}\n{}{}\n{}{}\n", kNodePid, process->pid, kNodeStarted,
                        process->start_time, kNodeBoot, process->boot_id);
  }
  return text;
}

// The number after prefix at the start of line, if it's there.
template <typename T>
static std::optional<T> number_after(std::string_view line, std::string_view prefix) {
  if (!line.starts_with(prefix)) {
    return std::nullopt;
  }
  line.remove_prefix(prefix.size());
  T value{};
  if (const auto [_, ec] = std::from_chars(line.data(), line.data() + line.size(), value);
      ec != std::errc{}) {
    return std::nullopt;
  }
  return value;
}

std::optional<node_process_t> ParseNodeSemaphoreText(const std::string& text) {
  node_process_t p;
  for (const auto& line : SplitString(text, "\r\n", true)) {
    if (const auto pid = number_after<int>(line, kNodePid)) {
      p.pid = *pid;
    } else if (const auto start = number_after<std::uint64_t>(line, kNodeStarted)) {
      p.start_time = *start;
    } else if (line.starts_with(kNodeBoot)) {
      p.boot_id = StringTrim(line.substr(sizeof kNodeBoot - 1));
    }
  }
  if (p.pid <= 0) {
    return std::nullopt;
  }
  return p;
}

} // namespace wwiv::wwivd
