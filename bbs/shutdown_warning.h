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
#ifndef INCLUDED_BBS_SHUTDOWN_WARNING_H
#define INCLUDED_BBS_SHUTDOWN_WARNING_H

#include <chrono>
#include <optional>
#include <string>

namespace wwiv::bbs {

/** When to warn a caller that the system is shutting down, and what to say. */
class ShutdownWarning final {
public:
  using time_point = std::chrono::system_clock::time_point;

  /** The system shuts down at when. */
  void set(time_point when);
  /** Seconds until the shutdown (0 once it's time), or nullopt if there's none. */
  [[nodiscard]] std::optional<long> seconds_left(time_point now) const;
  /**
   * The warning due now: once right away, then with 5 minutes, 1 minute and 15
   * seconds left. nullopt if none is.
   */
  [[nodiscard]] std::optional<std::string> warning(time_point now);

private:
  std::optional<time_point> when_;
  /** The next warning is due when this many seconds are left, or fewer. */
  long next_{0};
};

/**
 * Seconds until wwivd shuts the system down, or nullopt if it isn't about to.
 */
[[nodiscard]] std::optional<long> seconds_to_shutdown();

/**
 * Checks (at most once a second) whether wwivd is shutting down. Shows the
 * caller a warning when one is due, and logs them off when it's time. Called
 * while the BBS waits for a key.
 */
void check_for_shutdown();

} // namespace wwiv::bbs

#endif
