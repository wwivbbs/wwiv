/**************************************************************************/
/*                                                                        */
/*                            WWIV Version 5                              */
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
#ifndef INCLUDED_SDK_MSGAPI_HYPHEN_WRAP_H
#define INCLUDED_SDK_MSGAPI_HYPHEN_WRAP_H

#include <string>
#include <string_view>

namespace wwiv::sdk::msgapi {

// The hyphen-wrap marker, saved just before the trailing ^A of a line that
// FSED soft-wrapped after an in-word hyphen ("well-" / "known"):
// ^C (^X03) followed by ^F (^X06).
//
// Existing readers ignore it:
// - WWIV output (Output::outstr) treats ^C as the start of a heart color
//   code and swallows the character after it when that character is below a
//   space, so ^C^F prints nothing and changes no color. The classic reader
//   (display_message_text) only intercepts ^A, ^B, ^D, CR, LF, ^Z and ESC,
//   so ^C^F reaches outstr intact.
// - WWIVToFidoText() skips ^C and the character after it.
// - QWK export skips ^C and the character after it when colors are removed
//   or converted.
// - The FSED line_t parser drops ^C and the character after it.
// A second ^A would not work: the message reader, the full screen reader and
// WWIVToFidoText() remove only one trailing ^A, so the extra ^A would stay in
// the text.
inline constexpr std::string_view kHyphenWrapMarker = "\x03\x06";

// If a saved line ends with the hyphen-wrap marker (the trailing ^A already
// removed), removes the marker and returns true.
inline bool strip_hyphen_wrap_marker(std::string& line) {
  if (!line.ends_with(kHyphenWrapMarker)) {
    return false;
  }
  line.resize(line.size() - kHyphenWrapMarker.size());
  return true;
}

} // namespace wwiv::sdk::msgapi

#endif
