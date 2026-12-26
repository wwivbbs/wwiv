/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2026, WWIV Software Services                */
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
#ifndef INCLUDED_BBS_SSH_DEUCESSH_H
#define INCLUDED_BBS_SSH_DEUCESSH_H

#include "core/net.h"
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deucessh.h>

namespace wwiv::bbs {

// The socket under a DeuceSSH session. DeuceSSH leaves the socket to the
// program, and every session in the process shares one pair of callbacks,
// which expect one of these as their data. The tests' client uses it too.
class DeuceSshSocket {
public:
  using time_point = std::chrono::steady_clock::time_point;

  // Reads and writes fail if no whole line has arrived by
  // first_line_deadline.
  explicit DeuceSshSocket(SOCKET s, time_point first_line_deadline = time_point::max());

  // Makes this the socket of session, which must not have started yet.
  void Attach(dssh_session session);
  // After this time, reads and writes that would wait fail instead.
  void set_deadline(time_point t) { deadline_ = t; }

  // Transfers exactly size bytes, as DeuceSSH requires. Returns 0 or a
  // DSSH_ERROR code.
  int Read(uint8_t* buf, size_t size, dssh_session session);
  int Write(const uint8_t* buf, size_t size, dssh_session session);

private:
  int Wait(dssh_session session, bool for_write) const;

  const SOCKET socket_;
  const time_point first_line_deadline_;
  std::atomic<time_point> deadline_{time_point::max()};
  std::atomic<bool> heard_{false};
};

} // namespace wwiv::bbs

#endif // INCLUDED_BBS_SSH_DEUCESSH_H
