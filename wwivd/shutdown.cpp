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
#include "sdk/shutdown_time.h"
#include <algorithm>
#include <chrono>
#include <set>

namespace wwiv::wwivd {

using namespace std::chrono;
using namespace std::chrono_literals;
using namespace wwiv::sdk;

// Longer than this, and a sysop has most likely mistyped it.
static constexpr int kMaxGraceSeconds = 60 * 60;

void WarnAndWait(const Config& config, const wwivd_config_t& c,
                 const std::map<const std::string, std::shared_ptr<NodeManager>>& nodes,
                 Sessions& sessions, const std::function<bool()>& hurry, milliseconds extra) {
  sessions.drain();
  const auto grace = seconds(std::clamp(c.shutdown_grace_seconds, 0, kMaxGraceSeconds));
  if (grace == 0s) {
    return;
  }
  // A whole second, so the BBS says "30 seconds" for 30, not 31.
  const auto when = floor<seconds>(system_clock::now() + grace);
  const auto end = steady_clock::now() + grace + extra;
  std::set<int> told;
  std::set<int> failed;
  // Every caller has a thread, also without a child (at wwivd's menu, or on
  // @telnet: or @rlogin:). The callout thread ends by itself, now that it's
  // been asked to.
  for (auto i = 0; sessions.running() > 0 && steady_clock::now() < end && !hurry(); i++) {
    if (i == 2) {
      LOG(INFO) << "Waiting up to " << grace.count()
                << " seconds for callers to finish. Stop wwivd again to hang them up now.";
    }
    // Again each second: a caller could have been given a node just before
    // this, and a BBS that's starting empties its scratch directory. A BBS that
    // already knows the time ignores it.
    const auto again = i % 10 == 0;
    for (const auto& b : c.bbses) {
      const auto it = nodes.find(b.name);
      if (!b.wwiv_bbs || it == nodes.end()) {
        continue;
      }
      for (const auto& n : it->second->nodes()) {
        if (n.acquired && n.pid > 0 && !n.leftover && (again || !told.contains(n.node))) {
          told.insert(n.node);
          if (!WriteShutdownTime(config, n.node, when) && failed.insert(n.node).second) {
            LOG(WARNING) << "Unable to tell node #" << n.node << " about the shutdown.";
          }
        }
      }
    }
    os::sleep_for(100ms);
  }
  for (const auto node : told) {
    RemoveShutdownTime(config, node);
  }
}

} // namespace wwiv::wwivd
