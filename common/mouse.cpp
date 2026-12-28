/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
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
/*                                                                        */
/**************************************************************************/
#include "common/mouse.h"

#include "common/context.h"
#include "common/input.h"
#include "common/output.h"
#include "sdk/user.h"

#include <string>

namespace wwiv::common {

namespace {

// Mouse reporting is only for remote ANSI callers.  The local console does
// not read mouse reports, and non-ANSI callers get nothing they did not ask
// for.
bool caller_can_use_mouse(Input& in) {
  return in.sess().incom() && in.sess().ok_modem_stuff() && in.user().ansi();
}

// Writes straight to the caller (not to the local screen, which would show
// the codes as text).  Flushes first so the codes stay in order with
// anything already buffered.
void send_to_caller(Output& out, std::string_view codes) {
  out.flush();
  out.rputs(std::string(codes));
}

} // namespace

ScopedMouseReporting::ScopedMouseReporting(Output& out, Input& in) : out_(out), in_(in) {
  if (in_.mouse_reporting_enabled() || !caller_can_use_mouse(in_)) {
    return;
  }
  in_.begin_mouse_reporting();
  active_ = true;
  // Inside a pause the terminal stays off; the pause turns it back on.
  if (in_.mouse_reporting()) {
    send_to_caller(out_, kMouseReportingOn);
  }
}

ScopedMouseReporting::~ScopedMouseReporting() {
  if (!active_) {
    return;
  }
  const auto was_on = in_.mouse_reporting();
  in_.end_mouse_reporting();
  try {
    // No point writing to a caller who is gone, and nothing to turn off
    // if a pause already turned it off.
    if (was_on && !in_.mouse_reporting_enabled() && !in_.sess().hangup()) {
      send_to_caller(out_, kMouseReportingOff);
    }
  } catch (...) {
    // Never throw from a destructor.
  }
}

ScopedMousePause::ScopedMousePause(Output& out, Input& in) : out_(out), in_(in) {
  if (!in_.mouse_reporting_enabled()) {
    return;
  }
  const auto was_on = in_.mouse_reporting();
  in_.begin_mouse_pause();
  paused_ = true;
  if (was_on) {
    send_to_caller(out_, kMouseReportingOff);
  }
}

ScopedMousePause::~ScopedMousePause() {
  if (!paused_) {
    return;
  }
  try {
    in_.end_mouse_pause();
    if (in_.mouse_reporting() && !in_.sess().hangup()) {
      send_to_caller(out_, kMouseReportingOn);
    }
  } catch (...) {
    // Never throw from a destructor.
  }
}

} // namespace wwiv::common
