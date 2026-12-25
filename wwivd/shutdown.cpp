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
#include "wwivd/shutdown.h"

#include "core/log.h"
#include "core/os.h"
#include "fmt/format.h"
#include "sdk/instance_message.h"
#include <algorithm>
#include <chrono>
#include <string>

namespace wwiv::wwivd {

using namespace std::chrono;
using namespace std::chrono_literals;
using namespace wwiv::sdk;

// Longer than this, and a sysop has most likely mistyped it.
static constexpr int kMaxGraceSeconds = 60 * 60;

static std::string ShutdownMessage(int grace) {
  const auto time = grace < 120 ? fmt::format("{} seconds", grace)
                                : fmt::format("{} minutes", grace / 60);
  return fmt::format("The system is shutting down in {}. Please finish up and log off.", time);
}

void WarnAndWait(const Config& config, const wwivd_config_t& c,
                 const std::map<const std::string, std::shared_ptr<NodeManager>>& nodes,
                 Sessions& sessions, const std::function<bool()>& hurry) {
  sessions.drain();
  const auto grace = std::clamp(c.shutdown_grace_seconds, 0, kMaxGraceSeconds);
  if (grace == 0) {
    return;
  }
  for (const auto& b : c.bbses) {
    const auto it = nodes.find(b.name);
    if (!b.wwiv_bbs || it == nodes.end()) {
      continue;
    }
    for (const auto& n : it->second->nodes()) {
      if (n.acquired && !n.leftover &&
          !send_instance_string(config, instance_message_type_t::system, n.node, 0, 0,
                                ShutdownMessage(grace))) {
        LOG(WARNING) << "Unable to tell node #" << n.node << " about the shutdown.";
      }
    }
  }
  LOG(INFO) << "Waiting up to " << grace
            << " seconds for callers to finish. Stop wwivd again to hang them up now.";
  const auto end = steady_clock::now() + seconds(grace);
  // Every caller has a thread, also without a child (at wwivd's menu, or on
  // @telnet: or @rlogin:). The callout thread ends by itself, now that it's
  // been asked to.
  while (sessions.running() > 0 && steady_clock::now() < end && !hurry()) {
    os::sleep_for(100ms);
  }
}

} // namespace wwiv::wwivd
