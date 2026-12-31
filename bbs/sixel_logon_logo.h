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
#ifndef INCLUDED_BBS_SIXEL_LOGON_LOGO_H
#define INCLUDED_BBS_SIXEL_LOGON_LOGO_H

#include <cstdint>
#include <vector>

namespace wwiv::bbs {

/**
 * The classic colored WWIV logo, decoded to RGB with a transparency mask.
 * Logo by Surgical Steel.
 */
struct SixelLogonLogo {
  int width{0};
  int height{0};
  // 3 bytes per pixel, row by row.
  std::vector<uint8_t> rgb;
  // 1 where the pixel is part of the logo, 0 where it is transparent.
  std::vector<uint8_t> opaque;
};

/** Returns the embedded logo (decoded once, on first use). */
[[nodiscard]] const SixelLogonLogo& GetSixelLogonLogo();

} // namespace wwiv::bbs

#endif
