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
#include "bbs/shutdown_warning.h"

#include "bbs/application.h"
#include "bbs/bbs.h"
#include "common/output.h"
#include "common/pause.h"
#include "core/log.h"
#include "core/scope_exit.h"
#include "fmt/format.h"
#include "sdk/shutdown_time.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <chrono>
#include <optional>
#include <string>

namespace wwiv::bbs {

using namespace std::chrono;
using namespace std::chrono_literals;
using namespace wwiv::common;

void ShutdownWarning::set(time_point when) {
  if (when_ == when) {
    // wwivd repeats it, in case it was missed.
    return;
  }
  when_ = when;
  // The first one is due at once.
  next_ = std::numeric_limits<long>::max();
}

std::optional<long> ShutdownWarning::seconds_left(time_point now) const {
  if (!when_) {
    return std::nullopt;
  }
  return static_cast<long>(std::max<int64_t>(0, ceil<seconds>(*when_ - now).count()));
}

std::optional<std::string> ShutdownWarning::warning(time_point now) {
  const auto left = seconds_left(now);
  if (!left || *left > next_) {
    return std::nullopt;
  }
  next_ = -1;
  for (const auto at : {300L, 60L, 15L}) {
    if (at < *left) {
      next_ = at;
      break;
    }
  }
  if (*left == 0) {
    return "The system is shutting down now.";
  }
  const auto time = *left >= 120 ? fmt::format("{} minutes", (*left + 30) / 60)
                    : *left == 1 ? std::string("1 second")
                                 : fmt::format("{} seconds", *left);
  return fmt::format("The system is shutting down in {}. Please finish up and log off.", time);
}

static ShutdownWarning shutdown_warning;

std::optional<long> seconds_to_shutdown() {
  return shutdown_warning.seconds_left(system_clock::now());
}

static void show_warning(const std::string& text) {
  if (bout.show_notice(text)) {
    return;
  }
  // Waiting at a pause prompt here would keep the caller on past the end.
  TempDisablePause disable_pause(bout);
  const auto line = bout.SaveCurrentLine();
  bout.nl(2);
  bout.outchr('\a');
  bout.outstr("|#6[SYSTEM ANNOUNCEMENT] |#7> |#2");
  bout.pl(text);
  bout.nl();
  bout.RestoreCurrentLine(line);
}

void check_for_shutdown() {
  static steady_clock::time_point last_check;
  static auto busy = false;
  if (busy || a()->sess().hangup() || steady_clock::now() - last_check < 1s) {
    return;
  }
  last_check = steady_clock::now();
  // Showing the warning, or logging off, can wait for a key too.
  busy = true;
  auto at_exit = core::finally([] { busy = false; });

  const auto now = system_clock::now();
  if (const auto when = sdk::TakeShutdownTime(a()->sess().dirs().scratch_directory())) {
    // One from long ago was left behind by a wwivd that was killed.
    if (*when > now - 1min) {
      shutdown_warning.set(*when);
    }
  }
  if (const auto text = shutdown_warning.warning(now)) {
    LOG(INFO) << "Warned the caller: " << *text;
    show_warning(*text);
  }
  if (shutdown_warning.seconds_left(now) == 0) {
    a()->Hangup();
  }
}

} // namespace wwiv::bbs
