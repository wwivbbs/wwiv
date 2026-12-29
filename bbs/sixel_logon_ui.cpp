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
#include "bbs/sixel_logon_ui.h"

#include "bbs/sixel_logon_logo.h"

#include "bbs/bbs.h"
#include "bbs/bbsutl.h"
#include "bbs/confutil.h"
#include "bbs/bbsutl1.h"
#include "bbs/finduser.h"
#include "bbs/inetmsg.h"
#include "bbs/instmsg.h"
#include "bbs/newuser.h"
#include "bbs/sysoplog.h"
#include "bbs/trashcan.h"
#include "bbs/utility.h"
#include "bbs/wqscn.h"
#include "common/image_preview.h"
#include "common/input.h"
#include "common/mouse.h"
#include "common/output.h"
#include "common/remote_io.h"
#include "core/file.h"
#include "core/inifile.h"
#include "core/log.h"
#include "core/scope_exit.h"
#include "core/strings.h"
#include "core/version.h"
#include "fmt/format.h"
#include "local_io/keycodes.h"
#include "local_io/wconstants.h"
#include "sdk/filenames.h"
#include "sdk/names.h"
#include "sdk/status.h"
#include "sdk/user.h"

#if __has_include("sdk/user_password.h")
#include "sdk/user_password.h"
#include "sdk/usermanager.h"
#define WWIV_HAS_USER_PASSWORD_HASH 1
#else
#define WWIV_HAS_USER_PASSWORD_HASH 0
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <mutex>
#include <unordered_map>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::local::io;
using namespace wwiv::strings;

namespace wwiv::bbs {

namespace {

constexpr int kGridCols = 80;
constexpr int kGridRows = 24;
constexpr size_t kMaxCacheEntries = 32;

// Minimalist dark-slate and alternate theme palettes.
constexpr SixelLogonPalette kSlatePalette{
    "slate",
    {11, 16, 24},    // bg_top
    {17, 24, 39},    // bg_bottom
    {23, 33, 49},    // grid_line
    {22, 29, 41},    // card_bg (#161d29)
    {51, 65, 85},    // card_border
    {30, 41, 59},    // header_left
    {15, 23, 42},    // header_right
    {56, 189, 248},  // accent (#38bdf8)
    {241, 245, 249}, // title_fg
    {148, 163, 184}, // subtitle_fg
    {148, 163, 184}, // label_fg
    {15, 23, 34},    // input_bg
    {51, 65, 85},    // input_border
    {20, 34, 52},    // input_focus_bg
    {241, 245, 249}, // input_fg
    {14, 116, 144},  // btn_primary_bg
    {248, 250, 252}, // btn_primary_fg
    {30, 41, 59},    // btn_secondary_bg
    {203, 213, 225}, // btn_secondary_fg
    {248, 113, 113}, // error_fg
    {100, 116, 139}, // hint_fg
};

constexpr SixelLogonPalette kAmberPalette{
    "amber",
    {18, 14, 10},
    {28, 21, 14},
    {40, 31, 21},
    {28, 22, 16},
    {87, 68, 44},
    {44, 33, 21},
    {24, 18, 12},
    {245, 158, 11},
    {254, 243, 199},
    {217, 179, 120},
    {214, 180, 132},
    {19, 15, 11},
    {92, 72, 46},
    {42, 31, 18},
    {254, 243, 199},
    {180, 83, 9},
    {255, 251, 235},
    {44, 34, 22},
    {253, 230, 138},
    {248, 113, 113},
    {146, 120, 88},
};

constexpr SixelLogonPalette kGreenPalette{
    "green",
    {8, 17, 12},
    {12, 26, 18},
    {18, 38, 26},
    {14, 28, 20},
    {38, 79, 54},
    {20, 45, 31},
    {10, 24, 16},
    {52, 211, 153},
    {236, 253, 245},
    {134, 209, 173},
    {134, 209, 173},
    {9, 19, 13},
    {38, 79, 54},
    {16, 42, 28},
    {236, 253, 245},
    {5, 122, 85},
    {236, 253, 245},
    {20, 45, 31},
    {167, 243, 208},
    {248, 113, 113},
    {82, 130, 102},
};

constexpr SixelLogonPalette kMidnightPalette{
    "midnight",
    {9, 13, 26},
    {17, 24, 48},
    {26, 36, 68},
    {17, 24, 44},
    {55, 65, 108},
    {30, 38, 74},
    {15, 20, 42},
    {129, 140, 248},
    {238, 242, 255},
    {165, 180, 252},
    {165, 180, 252},
    {11, 16, 32},
    {55, 65, 108},
    {24, 34, 68},
    {238, 242, 255},
    {79, 70, 229},
    {238, 242, 255},
    {30, 38, 74},
    {199, 210, 254},
    {251, 113, 133},
    {112, 126, 175},
};

constexpr SixelLogonPalette kRetroPalette{
    "retro",
    {8, 14, 34},
    {14, 24, 54},
    {22, 36, 76},
    {16, 26, 56},
    {56, 98, 158},
    {24, 44, 92},
    {12, 22, 52},
    {34, 211, 238},
    {250, 204, 21},
    {125, 211, 252},
    {147, 197, 253},
    {10, 18, 40},
    {56, 98, 158},
    {20, 38, 78},
    {248, 250, 252},
    {8, 145, 178},
    {255, 255, 255},
    {24, 44, 92},
    {186, 230, 253},
    {248, 113, 113},
    {108, 142, 190},
};

// Compact 8x8 bitmap font for printable ASCII 32..126 (bit 7 = leftmost pixel).
// Used to draw crisp, bold header text directly into the procedural Sixel card.
constexpr std::array<std::array<uint8_t, 8>, 95> kFont8x8 = {{
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // ' '
    {0x18, 0x3C, 0x3C, 0x18, 0x18, 0x00, 0x18, 0x00}, // '!'
    {0x6C, 0x6C, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00}, // '"'
    {0x6C, 0x6C, 0xFE, 0x6C, 0xFE, 0x6C, 0x6C, 0x00}, // '#'
    {0x18, 0x3E, 0x60, 0x3C, 0x06, 0x7C, 0x18, 0x00}, // '$'
    {0x00, 0xC6, 0xCC, 0x18, 0x30, 0x66, 0xC6, 0x00}, // '%'
    {0x38, 0x6C, 0x38, 0x76, 0xDC, 0xCC, 0x76, 0x00}, // '&'
    {0x18, 0x18, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00}, // '''
    {0x0C, 0x18, 0x30, 0x30, 0x30, 0x18, 0x0C, 0x00}, // '('
    {0x30, 0x18, 0x0C, 0x0C, 0x0C, 0x18, 0x30, 0x00}, // ')'
    {0x00, 0x66, 0x3C, 0xFF, 0x3C, 0x66, 0x00, 0x00}, // '*'
    {0x00, 0x18, 0x18, 0x7E, 0x18, 0x18, 0x00, 0x00}, // '+'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x30}, // ','
    {0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00}, // '-'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00}, // '.'
    {0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0x80, 0x00}, // '/'
    {0x7C, 0xC6, 0xCE, 0xD6, 0xE6, 0xC6, 0x7C, 0x00}, // '0'
    {0x18, 0x38, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00}, // '1'
    {0x7C, 0xC6, 0x06, 0x1C, 0x30, 0x60, 0xFE, 0x00}, // '2'
    {0x7C, 0xC6, 0x06, 0x3C, 0x06, 0xC6, 0x7C, 0x00}, // '3'
    {0x1C, 0x3C, 0x6C, 0xCC, 0xFE, 0x0C, 0x0C, 0x00}, // '4'
    {0xFE, 0xC0, 0xFC, 0x06, 0x06, 0xC6, 0x7C, 0x00}, // '5'
    {0x3C, 0x60, 0xC0, 0xFC, 0xC6, 0xC6, 0x7C, 0x00}, // '6'
    {0xFE, 0xC6, 0x0C, 0x18, 0x30, 0x30, 0x30, 0x00}, // '7'
    {0x7C, 0xC6, 0xC6, 0x7C, 0xC6, 0xC6, 0x7C, 0x00}, // '8'
    {0x7C, 0xC6, 0xC6, 0x7E, 0x06, 0x0C, 0x78, 0x00}, // '9'
    {0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00}, // ':'
    {0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x30, 0x00}, // ';'
    {0x0C, 0x18, 0x30, 0x60, 0x30, 0x18, 0x0C, 0x00}, // '<'
    {0x00, 0x00, 0x7E, 0x00, 0x7E, 0x00, 0x00, 0x00}, // '='
    {0x60, 0x30, 0x18, 0x0C, 0x18, 0x30, 0x60, 0x00}, // '>'
    {0x7C, 0xC6, 0x0C, 0x18, 0x18, 0x00, 0x18, 0x00}, // '?'
    {0x7C, 0xC6, 0xDE, 0xDE, 0xDC, 0xC0, 0x7C, 0x00}, // '@'
    {0x38, 0x6C, 0xC6, 0xC6, 0xFE, 0xC6, 0xC6, 0x00}, // 'A'
    {0xFC, 0xC6, 0xC6, 0xFC, 0xC6, 0xC6, 0xFC, 0x00}, // 'B'
    {0x3C, 0x66, 0xC0, 0xC0, 0xC0, 0x66, 0x3C, 0x00}, // 'C'
    {0xF8, 0xCC, 0xC6, 0xC6, 0xC6, 0xCC, 0xF8, 0x00}, // 'D'
    {0xFE, 0xC0, 0xC0, 0xF8, 0xC0, 0xC0, 0xFE, 0x00}, // 'E'
    {0xFE, 0xC0, 0xC0, 0xF8, 0xC0, 0xC0, 0xC0, 0x00}, // 'F'
    {0x3C, 0x66, 0xC0, 0xCE, 0xC6, 0x66, 0x3E, 0x00}, // 'G'
    {0xC6, 0xC6, 0xC6, 0xFE, 0xC6, 0xC6, 0xC6, 0x00}, // 'H'
    {0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00}, // 'I'
    {0x1E, 0x0C, 0x0C, 0x0C, 0xCC, 0xCC, 0x78, 0x00}, // 'J'
    {0xC6, 0xCC, 0xD8, 0xF0, 0xD8, 0xCC, 0xC6, 0x00}, // 'K'
    {0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xC0, 0xFE, 0x00}, // 'L'
    {0xC6, 0xEE, 0xFE, 0xD6, 0xC6, 0xC6, 0xC6, 0x00}, // 'M'
    {0xC6, 0xE6, 0xF6, 0xDE, 0xCE, 0xC6, 0xC6, 0x00}, // 'N'
    {0x7C, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00}, // 'O'
    {0xFC, 0xC6, 0xC6, 0xFC, 0xC0, 0xC0, 0xC0, 0x00}, // 'P'
    {0x7C, 0xC6, 0xC6, 0xC6, 0xD6, 0xDE, 0x7C, 0x06}, // 'Q'
    {0xFC, 0xC6, 0xC6, 0xFC, 0xD8, 0xCC, 0xC6, 0x00}, // 'R'
    {0x7C, 0xC6, 0xC0, 0x7C, 0x06, 0xC6, 0x7C, 0x00}, // 'S'
    {0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00}, // 'T'
    {0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00}, // 'U'
    {0xC6, 0xC6, 0xC6, 0xC6, 0x6C, 0x38, 0x10, 0x00}, // 'V'
    {0xC6, 0xC6, 0xC6, 0xD6, 0xFE, 0xEE, 0xC6, 0x00}, // 'W'
    {0xC6, 0x6C, 0x38, 0x38, 0x6C, 0xC6, 0xC6, 0x00}, // 'X'
    {0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x18, 0x00}, // 'Y'
    {0xFE, 0x06, 0x0C, 0x18, 0x30, 0x60, 0xFE, 0x00}, // 'Z'
    {0x3C, 0x30, 0x30, 0x30, 0x30, 0x30, 0x3C, 0x00}, // '['
    {0xC0, 0x60, 0x30, 0x18, 0x0C, 0x06, 0x02, 0x00}, // '\'
    {0x3C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x3C, 0x00}, // ']'
    {0x10, 0x38, 0x6C, 0xC6, 0x00, 0x00, 0x00, 0x00}, // '^'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00}, // '_'
    {0x30, 0x18, 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00}, // '`'
    {0x00, 0x00, 0x78, 0x0C, 0x7C, 0xCC, 0x76, 0x00}, // 'a'
    {0xC0, 0xC0, 0xDC, 0xE6, 0xC6, 0xC6, 0xDC, 0x00}, // 'b'
    {0x00, 0x00, 0x7C, 0xC6, 0xC0, 0xC6, 0x7C, 0x00}, // 'c'
    {0x06, 0x06, 0x76, 0xCE, 0xC6, 0xC6, 0x7E, 0x00}, // 'd'
    {0x00, 0x00, 0x7C, 0xC6, 0xFE, 0xC0, 0x7C, 0x00}, // 'e'
    {0x1C, 0x30, 0x7C, 0x30, 0x30, 0x30, 0x30, 0x00}, // 'f'
    {0x00, 0x00, 0x76, 0xCE, 0xC6, 0x7E, 0x06, 0x7C}, // 'g'
    {0xC0, 0xC0, 0xDC, 0xE6, 0xC6, 0xC6, 0xC6, 0x00}, // 'h'
    {0x18, 0x00, 0x38, 0x18, 0x18, 0x18, 0x3C, 0x00}, // 'i'
    {0x06, 0x00, 0x0E, 0x06, 0x06, 0x66, 0x66, 0x3C}, // 'j'
    {0xC0, 0xC0, 0xCC, 0xD8, 0xF0, 0xD8, 0xCC, 0x00}, // 'k'
    {0x38, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00}, // 'l'
    {0x00, 0x00, 0xEC, 0xFE, 0xD6, 0xC6, 0xC6, 0x00}, // 'm'
    {0x00, 0x00, 0xDC, 0xE6, 0xC6, 0xC6, 0xC6, 0x00}, // 'n'
    {0x00, 0x00, 0x7C, 0xC6, 0xC6, 0xC6, 0x7C, 0x00}, // 'o'
    {0x00, 0x00, 0xDC, 0xE6, 0xC6, 0xFC, 0xC0, 0xC0}, // 'p'
    {0x00, 0x00, 0x76, 0xCE, 0xC6, 0x7E, 0x06, 0x06}, // 'q'
    {0x00, 0x00, 0xDC, 0xE6, 0xC0, 0xC0, 0xC0, 0x00}, // 'r'
    {0x00, 0x00, 0x7E, 0xC0, 0x7C, 0x06, 0xFC, 0x00}, // 's'
    {0x30, 0x30, 0x7C, 0x30, 0x30, 0x34, 0x18, 0x00}, // 't'
    {0x00, 0x00, 0xC6, 0xC6, 0xC6, 0xCE, 0x76, 0x00}, // 'u'
    {0x00, 0x00, 0xC6, 0xC6, 0x6C, 0x38, 0x10, 0x00}, // 'v'
    {0x00, 0x00, 0xC6, 0xC6, 0xD6, 0xFE, 0x6C, 0x00}, // 'w'
    {0x00, 0x00, 0xC6, 0x6C, 0x38, 0x6C, 0xC6, 0x00}, // 'x'
    {0x00, 0x00, 0xC6, 0xC6, 0xC6, 0x7E, 0x06, 0x7C}, // 'y'
    {0x00, 0x00, 0xFE, 0x0C, 0x38, 0x60, 0xFE, 0x00}, // 'z'
    {0x0E, 0x18, 0x18, 0x70, 0x18, 0x18, 0x0E, 0x00}, // '{'
    {0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x18, 0x00}, // '|'
    {0x70, 0x18, 0x18, 0x0E, 0x18, 0x18, 0x70, 0x00}, // '}'
    {0x76, 0xDC, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // '~'
}};

std::mutex g_cache_mutex;
std::unordered_map<std::string, std::string> g_sixel_cache;

uint8_t LerpByte(uint8_t a, uint8_t b, int num, int den) noexcept {
  if (den <= 0) {
    return a;
  }
  const int v = static_cast<int>(a) + (static_cast<int>(b) - static_cast<int>(a)) * num / den;
  return static_cast<uint8_t>(std::clamp(v, 0, 255));
}

RgbColor LerpColor(const RgbColor& a, const RgbColor& b, int num, int den) noexcept {
  return {LerpByte(a.r, b.r, num, den), LerpByte(a.g, b.g, num, den),
          LerpByte(a.b, b.b, num, den)};
}

void PutPixel(rgb_image_t& img, int x, int y, const RgbColor& c) noexcept {
  if (x < 0 || y < 0 || x >= img.width || y >= img.height) {
    return;
  }
  const auto idx = static_cast<size_t>((y * img.width + x) * 3);
  img.rgb[idx] = c.r;
  img.rgb[idx + 1] = c.g;
  img.rgb[idx + 2] = c.b;
}

void FillRect(rgb_image_t& img, int x0, int y0, int w, int h, const RgbColor& c) noexcept {
  const int x1 = std::min(img.width, x0 + w);
  const int y1 = std::min(img.height, y0 + h);
  x0 = std::max(0, x0);
  y0 = std::max(0, y0);
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      PutPixel(img, x, y, c);
    }
  }
}

void StrokeRect(rgb_image_t& img, int x0, int y0, int w, int h, int thickness,
                const RgbColor& c) noexcept {
  FillRect(img, x0, y0, w, thickness, c);
  FillRect(img, x0, y0 + h - thickness, w, thickness, c);
  FillRect(img, x0, y0, thickness, h, c);
  FillRect(img, x0 + w - thickness, y0, thickness, h, c);
}

void DrawBitmapText(rgb_image_t& img, int x, int y, std::string_view text, int scale,
                    const RgbColor& c) noexcept {
  const int advance = 8 * scale;
  int cx = x;
  for (char raw : text) {
    const unsigned char uc = static_cast<unsigned char>(raw);
    const size_t idx = (uc >= 32 && uc <= 126) ? static_cast<size_t>(uc - 32) : 0;
    const auto& glyph = kFont8x8[idx];
    for (int gy = 0; gy < 8; ++gy) {
      const uint8_t row_bits = glyph[gy];
      for (int gx = 0; gx < 8; ++gx) {
        if ((row_bits & (0x80u >> gx)) != 0) {
          FillRect(img, cx + gx * scale, y + gy * scale, scale, scale, c);
        }
      }
    }
    cx += advance;
  }
}

void DrawCenteredText(rgb_image_t& img, int area_x, int area_w, int y, std::string_view text,
                      int scale, const RgbColor& c) noexcept {
  if (text.empty()) {
    return;
  }
  const int char_w = 8 * scale;
  const int max_chars = std::max(1, (area_w - 8) / char_w);
  if (static_cast<int>(text.size()) > max_chars) {
    text = text.substr(0, static_cast<size_t>(max_chars));
  }
  const int text_w = static_cast<int>(text.size()) * char_w;
  const int start_x = area_x + (area_w - text_w) / 2;
  DrawBitmapText(img, start_x, y, text, scale, c);
}

// SyncTERM's default 80x25 (and 80x24 with its status line) VGA font.
constexpr int kSyncTermCellWidth = 8;
constexpr int kSyncTermCellHeight = 16;
// VT340-style cell, the previous fallback for every terminal.
constexpr int kDefaultCellWidth = 10;
constexpr int kDefaultCellHeight = 20;

// True if a cell size is plausible for a text terminal.
bool PlausibleCellSize(int cell_w, int cell_h) noexcept {
  // 8x8 (80x43/80x50) is a real SyncTERM font, so heights below 10 are valid.
  return cell_w >= 4 && cell_w <= 32 && cell_h >= 6 && cell_h <= 64;
}

// Pixel geometry of the 80x24 Sixel card. canvas_w/canvas_h are the image
// size; cell positions are mapped from character columns and rows onto that
// size, so a fractional cell (text area pixels / columns) lands on the same
// pixel boundaries the terminal uses for ANSI text.
struct CardGeometry {
  int canvas_w{0};
  int canvas_h{0};
  // Nominal integer cell, used only for decorative spacing.
  int cell_w{0};
  int cell_h{0};

  [[nodiscard]] int ColX(int col0) const {
    return static_cast<int>(std::lround(static_cast<double>(col0) * canvas_w / kGridCols));
  }
  [[nodiscard]] int RowY(int row0) const {
    return static_cast<int>(std::lround(static_cast<double>(row0) * canvas_h / kGridRows));
  }
};

CardGeometry MakeCardGeometry(int cell_w, int cell_h, int canvas_w, int canvas_h) {
  CardGeometry g;
  g.cell_w = cell_w;
  g.cell_h = cell_h;
  g.canvas_w = canvas_w > 0 ? canvas_w : kGridCols * cell_w;
  g.canvas_h = canvas_h > 0 ? canvas_h : kGridRows * cell_h;
  return g;
}

bool PlausibleCanvas(int canvas_w, int canvas_h) noexcept {
  return canvas_w >= kGridCols * 4 && canvas_w <= kGridCols * 32 &&
         canvas_h >= kGridRows * 6 && canvas_h <= kGridRows * 64;
}

rgb_image_t CreateBackgroundCanvas(const SixelLogonPalette& pal, const CardGeometry& g) {
  rgb_image_t img;
  img.width = g.canvas_w;
  img.height = g.canvas_h;
  img.rgb.resize(static_cast<size_t>(img.width) * static_cast<size_t>(img.height) * 3u);

  for (int y = 0; y < img.height; ++y) {
    const auto bg = LerpColor(pal.bg_top, pal.bg_bottom, y, std::max(1, img.height - 1));
    const bool h_grid = (y % (std::max(1, g.cell_h) * 2) == 0);
    for (int x = 0; x < img.width; ++x) {
      const bool v_grid = (x % (std::max(1, g.cell_w) * 4) == 0);
      PutPixel(img, x, y, (h_grid || v_grid) ? pal.grid_line : bg);
    }
  }
  return img;
}

void DrawCardBase(rgb_image_t& img, const SixelLogonPalette& pal, const CellRect& card,
                  const CellRect& header, std::string_view title, std::string_view subtitle,
                  const CardGeometry& g) {
  const int cx = g.ColX(card.col - 1);
  const int cy = g.RowY(card.row - 1);
  const int cw = g.ColX(card.col - 1 + card.width) - cx;
  const int ch = g.RowY(card.row - 1 + card.height) - cy;

  // Soft drop shadow beneath the card.
  FillRect(img, cx + 5, cy + 5, cw, ch, {4, 7, 12});

  // Solid dark card body (matches ANSI truecolor background for seamless overlays).
  FillRect(img, cx, cy, cw, ch, pal.card_bg);

  // Gradient header band.
  const int hx = g.ColX(header.col - 1);
  const int hy = g.RowY(header.row - 1);
  const int hw = g.ColX(header.col - 1 + header.width) - hx;
  const int hh = g.RowY(header.row - 1 + header.height) - hy;
  for (int y = hy; y < hy + hh; ++y) {
    for (int x = hx; x < hx + hw; ++x) {
      const auto col = LerpColor(pal.header_left, pal.header_right, x - hx, std::max(1, hw - 1));
      PutPixel(img, x, y, col);
    }
  }

  // Luminous accent rule along the bottom of the header band.
  FillRect(img, hx, hy + hh - 2, hw, 2, pal.accent);

  // Crisp outer card frame.
  StrokeRect(img, cx, cy, cw, ch, 2, pal.card_border);
  // Subtle top highlight inside the header.
  FillRect(img, cx + 2, cy + 2, cw - 4, 1, pal.accent);

  // Render dynamic BBS title and subtitle directly in the header pixels.
  const int title_scale = (static_cast<int>(title.size()) * 16 + 24 <= hw) ? 2 : 1;
  const int title_h = 8 * title_scale;
  const int sub_h = 8;
  const int gap = std::max(4, g.cell_h / 3);
  const int total_h = title_h + (subtitle.empty() ? 0 : gap + sub_h);
  const int title_y = hy + std::max(4, (hh - 2 - total_h) / 2);
  DrawCenteredText(img, hx, hw, title_y, title, title_scale, pal.title_fg);
  if (!subtitle.empty()) {
    DrawCenteredText(img, hx, hw, title_y + title_h + gap, subtitle, 1, pal.subtitle_fg);
  }
}

void DrawInputWell(rgb_image_t& img, const SixelLogonPalette& pal, const CellRect& r,
                   const CardGeometry& g) {
  // The ANSI fill paints exactly r.width cells starting at r.col. The well is
  // those cells plus a 2 px border on each side, so the right border sits just
  // past the last painted cell.
  const int x = g.ColX(r.col - 1) - 2;
  const int y = g.RowY(r.row - 1) - 1;
  const int w = g.ColX(r.col - 1 + r.width) - g.ColX(r.col - 1) + 4;
  const int h = g.RowY(r.row - 1 + r.height) - g.RowY(r.row - 1) + 2;
  FillRect(img, x, y, w, h, pal.input_bg);
  StrokeRect(img, x, y, w, h, 1, pal.input_border);
}

void DrawButtonWell(rgb_image_t& img, const SixelLogonPalette& pal, const CellRect& r,
                    bool primary, const CardGeometry& g) {
  const int x = g.ColX(r.col - 1) - 2;
  const int y = g.RowY(r.row - 1) - 2;
  const int w = g.ColX(r.col - 1 + r.width) - g.ColX(r.col - 1) + 4;
  const int h = g.RowY(r.row - 1 + r.height) - g.RowY(r.row - 1) + 4;
  FillRect(img, x, y, w, h, primary ? pal.btn_primary_bg : pal.btn_secondary_bg);
  StrokeRect(img, x, y, w, h, 1, primary ? pal.accent : pal.card_border);
}

std::string LookupOrStoreCache(const std::string& key, const std::function<std::string()>& gen) {
  {
    std::lock_guard<std::mutex> lock(g_cache_mutex);
    if (const auto it = g_sixel_cache.find(key); it != g_sixel_cache.end()) {
      return it->second;
    }
  }
  auto rendered = gen();
  if (!rendered.empty()) {
    std::lock_guard<std::mutex> lock(g_cache_mutex);
    if (g_sixel_cache.size() >= kMaxCacheEntries) {
      g_sixel_cache.clear();
    }
    g_sixel_cache.emplace(key, rendered);
  }
  return rendered;
}

// Writes raw bytes straight to the remote caller without pipe-code parsing or
// extra newlines (critical for pinning an 80x24 Sixel image at row 1, col 1).
void SendRawRemote(std::string_view bytes) {
  bout.flush();
  if (!a()->sess().ok_modem_stuff() || bout.remoteIO() == nullptr) {
    return;
  }
  auto* io = bout.remoteIO();
  constexpr size_t kChunk = 1024;
  size_t offset = 0;
  while (offset < bytes.size() && !a()->sess().hangup() && io->connected()) {
    const auto n = std::min(kChunk, bytes.size() - offset);
    if (io->write(bytes.data() + offset, static_cast<unsigned int>(n)) == 0) {
      break;
    }
    offset += n;
  }
}

std::string AnsiMove(int row, int col) { return fmt::format("\x1b[{};{}H", row, col); }

// Sent before a card's Sixel background: hide the cursor, reset attributes,
// clear the screen, home the cursor, and set Sixel Display Mode (DECSDM,
// CSI ? 80 h). With DECSDM set, the image is drawn from the upper-left corner
// of the page and never scrolls the screen, even if it is a little taller than
// the text area. With it reset (the default), Sixel starts at the cursor and
// scrolls once it reaches the bottom, which would shift the background up
// while the ANSI text stays at its absolute rows.
constexpr char kBeginSixelCard[] = "\x1b[?25l\x1b[0m\x1b[2J\x1b[H\x1b[?80h";
// Sent after the background: restore Sixel scrolling for later images.
constexpr char kEndSixelCard[] = "\x1b[?80l";

std::string AnsiFgBg(const RgbColor& fg, const RgbColor& bg, bool bold = false) {
  return fmt::format("\x1b[{}38;2;{};{};{};48;2;{};{};{}m", bold ? "1;" : "0;", fg.r, fg.g, fg.b,
                     bg.r, bg.g, bg.b);
}

void DrawOverlayText(int row, int col, int width, std::string_view text, const RgbColor& fg,
                     const RgbColor& bg, bool bold = false, bool centered = false) {
  std::string display(text);
  if (static_cast<int>(display.size()) > width) {
    display.resize(static_cast<size_t>(width));
  }
  std::string padded;
  if (centered && static_cast<int>(display.size()) < width) {
    const int left_pad = (width - static_cast<int>(display.size())) / 2;
    const int right_pad = width - static_cast<int>(display.size()) - left_pad;
    padded.append(static_cast<size_t>(left_pad), ' ');
    padded.append(display);
    padded.append(static_cast<size_t>(right_pad), ' ');
  } else {
    padded = display;
    if (static_cast<int>(padded.size()) < width) {
      padded.append(static_cast<size_t>(width - static_cast<int>(padded.size())), ' ');
    }
  }
  SendRawRemote(AnsiMove(row, col) + AnsiFgBg(fg, bg, bold) + padded);
}

// Muted placeholder color: halfway between the hint color and the input
// background, so it stays clearly dimmer than typed text in every theme.
RgbColor PlaceholderColor(const RgbColor& bg, const SixelLogonPalette& pal) noexcept {
  return LerpColor(bg, pal.hint_fg, 1, 2);
}

void DrawInputField(const CellRect& r, const std::string& value, bool masked, bool focused,
                    const SixelLogonPalette& pal, std::string_view placeholder = {}) {
  std::string shown = masked ? std::string(value.size(), '*') : value;
  const int inner_w = std::max(1, r.width - 2);
  if (static_cast<int>(shown.size()) > inner_w) {
    shown = shown.substr(shown.size() - static_cast<size_t>(inner_w));
  }
  const auto& bg = focused ? pal.input_focus_bg : pal.input_bg;
  const bool show_placeholder = shown.empty() && !placeholder.empty();
  RgbColor fg = pal.input_fg;
  if (show_placeholder) {
    shown = std::string(placeholder.substr(0, static_cast<size_t>(inner_w)));
    fg = PlaceholderColor(bg, pal);
  }
  const std::string padded = " " + shown +
                             std::string(static_cast<size_t>(std::max(0, r.width - 1 - static_cast<int>(shown.size()))), ' ');
  SendRawRemote(AnsiMove(r.row, r.col) + AnsiFgBg(fg, bg, focused && !show_placeholder) + padded);
}

void PlaceCursorInField(const CellRect& r, const std::string& value) {
  SendRawRemote(AnsiMove(r.row, InputFieldCursorColumn(r, value)) + "\x1b[?25h");
}

void DrawButton(const CellRect& r, std::string_view label, bool primary, bool focused,
                const SixelLogonPalette& pal) {
  const auto bg = focused ? pal.accent : (primary ? pal.btn_primary_bg : pal.btn_secondary_bg);
  const auto fg = focused ? RgbColor{10, 15, 24}
                          : (primary ? pal.btn_primary_fg : pal.btn_secondary_fg);
  DrawOverlayText(r.row, r.col, r.width, label, fg, bg, true, true);
}

bool LooksLikeEmail(std::string_view email) {
  if (email.empty() || email.find(' ') != std::string_view::npos) {
    return false;
  }
  const auto at = email.find('@');
  if (at == std::string_view::npos || at == 0 || at + 1 >= email.size()) {
    return false;
  }
  const auto dot = email.find('.', at + 1);
  return dot != std::string_view::npos && dot > at + 1 && dot + 1 < email.size();
}

bool LooksLikeBirthday(std::string_view s) {
  if (s.size() < 6 || s.size() > 10) {
    return false;
  }
  const auto p1 = s.find('/');
  if (p1 == std::string_view::npos) {
    return false;
  }
  const auto p2 = s.find('/', p1 + 1);
  if (p2 == std::string_view::npos || p2 + 1 >= s.size()) {
    return false;
  }
  const auto m = to_number<int>(std::string(s.substr(0, p1)));
  const auto d = to_number<int>(std::string(s.substr(p1 + 1, p2 - p1 - 1)));
  const auto y = to_number<int>(std::string(s.substr(p2 + 1)));
  return m >= 1 && m <= 12 && d >= 1 && d <= 31 && y >= 0;
}

bool HasFirstAndLast(std::string_view s) {
  const auto trimmed = StringTrim(std::string(s));
  const auto sp = trimmed.find(' ');
  return sp != std::string::npos && sp > 0 && sp + 1 < trimmed.size();
}

// SIXEL_LOGON_LOGO (default Y) shows the classic WWIV logo above the Log On
// card. Per-instance [WWIV-n] overrides [WWIV], like the other SIXEL_LOGON keys.
bool LoadConfiguredLogo() {
  const IniFile ini(FilePath(a()->bbspath(), WWIV_INI),
                    {StrCat("WWIV-", a()->sess().instance_number()), INI_TAG});
  if (!ini.IsOpen()) {
    return true;
  }
  return ini.value<bool>("SIXEL_LOGON_LOGO", true);
}

SixelLogonTheme LoadConfiguredTheme() {
  const IniFile ini(FilePath(a()->bbspath(), WWIV_INI),
                    {StrCat("WWIV-", a()->sess().instance_number()), INI_TAG});
  if (!ini.IsOpen()) {
    return SixelLogonTheme::slate;
  }
  return ParseSixelLogonTheme(ini.value<std::string>("SIXEL_LOGON_THEME", "slate"));
}

int CurrentPasswordMaxLen() {
#if WWIV_HAS_USER_PASSWORD_HASH
  return std::max(a()->password_policy().max_length, LEGACY_PASSWORD_MAX_LENGTH);
#else
  return 8;
#endif
}

int CurrentPasswordMinLen() {
#if WWIV_HAS_USER_PASSWORD_HASH
  return a()->password_policy().min_length;
#else
  return 3;
#endif
}

bool VerifyCurrentUserPassword(const std::string& entered_pw) {
#if WWIV_HAS_USER_PASSWORD_HASH
  const auto& policy = a()->password_policy();
  const auto check = check_user_password(a()->user()->data, entered_pw, policy);
  if (!check.ok) {
    return false;
  }
  const auto action = logon_password_action(policy, entered_pw, check);
  if (action == logon_password_action_t::migrate) {
    if (backup_user_lst_before_password_hash(a()->config()->datadir()) &&
        migrate_legacy_password(a()->user()->data, entered_pw, policy.iterations)) {
      a()->WriteCurrentUser();
    }
  } else if (action == logon_password_action_t::rehash) {
    if (rehash_user_password(a()->user()->data, entered_pw, policy.iterations)) {
      a()->WriteCurrentUser();
    }
  }
  return true;
#else
  return ToStringUpperCase(entered_pw) == a()->user()->password();
#endif
}

void SaveNewUserPasswordOnRecord(const std::string& password) {
#if WWIV_HAS_USER_PASSWORD_HASH
  const auto& policy = a()->password_policy();
  a()->user()->password(legacy_password_filler());
  if (!set_user_password(a()->user()->data, password, policy)) {
    LOG(ERROR) << "Sixel New User UI: unable to hash password; falling back if legacy length.";
    if (static_cast<int>(password.size()) <= LEGACY_PASSWORD_MAX_LENGTH) {
      a()->user()->password(fold_password_case(password));
    }
  }
#else
  a()->user()->password(ToStringUpperCase(password));
#endif
}

// Remote caller's address, or an empty string if there is no remote I/O.
std::string RemoteAddress() {
  auto* io = bout.remoteIO();
  return io != nullptr ? io->remote_info().address : std::string();
}

// Compares two strings without returning early on the first difference, so
// the time taken does not depend on how many leading bytes match. The length
// difference is folded in as well.
bool ConstantTimeEquals(std::string_view a, std::string_view b) noexcept {
  unsigned int diff = static_cast<unsigned int>(a.size() ^ b.size());
  const size_t n = std::max(a.size(), b.size());
  for (size_t i = 0; i < n; ++i) {
    const unsigned char ca = i < a.size() ? static_cast<unsigned char>(a[i]) : 0;
    const unsigned char cb = i < b.size() ? static_cast<unsigned char>(b[i]) : 0;
    diff |= static_cast<unsigned int>(ca ^ cb);
  }
  return diff == 0;
}

void RecordFailedLogonAttempt() {
  a()->user()->increment_illegal_logons();
  a()->WriteCurrentUser();
  sysoplog(false, "");
  sysoplog(false, fmt::format("### ILLEGAL LOGON for {}", a()->user()->name_and_number()));
  sysoplog(false, "");
  a()->sess().user_num(0);
}

// Applies validated New User form values + silent auto-detected terminal defaults,
// then persists the new account via WWIV's existing newuser account helper.
bool CommitSixelNewUser(const std::vector<NewUserFieldSpec>& specs,
                        const std::vector<std::string>& values,
                        std::string* error_out) {
  if (a()->status_manager()->user_count() >= a()->config()->max_users()) {
    *error_out = "System is full and cannot accept new users.";
    return false;
  }
  if (a()->config()->closed_system()) {
    *error_out = "This system is currently closed to new users.";
    return false;
  }

  a()->sess().ResetQScanPointers(*a()->config());
  auto* u = a()->user();
  a()->reset_effective_sl();
  if (!User::CreateNewUserRecord(u, a()->config()->newuser_sl(), a()->config()->newuser_dsl(),
                                 a()->config()->newuser_restrict(), a()->config()->newuser_gold(),
                                 a()->newuser_colors, a()->newuser_bwcolors)) {
    *error_out = "Unable to initialize new user record.";
    return false;
  }
  u->CreateRandomPassword();

  std::string chosen_password;
  for (size_t i = 0; i < specs.size() && i < values.size(); ++i) {
    const auto val = StringTrim(values[i]);
    switch (specs[i].id) {
    case NewUserFieldId::handle:
      u->set_name(ToStringUpperCase(val));
      break;
    case NewUserFieldId::real_name:
      u->real_name(val);
      break;
    case NewUserFieldId::password:
      chosen_password = values[i];
      break;
    case NewUserFieldId::confirm_password:
      break;
    case NewUserFieldId::email:
      u->email_address(val);
      break;
    case NewUserFieldId::city_state: {
      if (const auto comma = val.find(','); comma != std::string::npos) {
        u->city(StringTrim(val.substr(0, comma)));
        u->state(ToStringUpperCase(StringTrim(val.substr(comma + 1))));
      } else {
        u->city(val);
      }
      break;
    }
    case NewUserFieldId::street:
      u->street(val);
      break;
    case NewUserFieldId::zipcode:
      u->zip_code(val);
      break;
    case NewUserFieldId::country:
      u->country(ToStringUpperCase(val));
      break;
    case NewUserFieldId::voice_phone:
      u->voice_phone(val);
      break;
    case NewUserFieldId::data_phone:
      u->data_phone(val);
      break;
    case NewUserFieldId::birthday: {
      const auto p1 = val.find('/');
      const auto p2 = (p1 != std::string::npos) ? val.find('/', p1 + 1) : std::string::npos;
      if (p1 != std::string::npos && p2 != std::string::npos) {
        const auto m = to_number<int>(val.substr(0, p1));
        const auto d = to_number<int>(val.substr(p1 + 1, p2 - p1 - 1));
        auto y = to_number<int>(val.substr(p2 + 1));
        if (y < 100) {
          y += (y >= 30 ? 1900 : 2000);
        }
        u->birthday_mdy(m, d, y);
      }
      break;
    }
    case NewUserFieldId::gender:
      if (!val.empty()) {
        u->gender(static_cast<char>(std::toupper(static_cast<unsigned char>(val[0]))));
      }
      break;
    case NewUserFieldId::callsign:
      u->callsign(ToStringUpperCase(val));
      break;
    case NewUserFieldId::computer_type:
      if (!val.empty()) {
        u->computer_type(to_number<int>(val));
      }
      break;
    }
  }

  SaveNewUserPasswordOnRecord(chosen_password);

  // Silently apply auto-detected terminal defaults (no legacy new-user prompt wall).
  u->set_flag(User::flag_ansi);
  u->set_flag(User::status_color);
  u->set_flag(User::extraColor);
  u->set_flag(User::pauseOnPage);
  u->set_flag(User::fullScreenReader);
  u->default_editor(0xff); // Internal FSED

  int width = 80;
  int lines = 24;
  if (const auto sso = bin.screen_size(); sso) {
    width = std::clamp(sso->x, 80, 160);
    lines = std::clamp(sso->y, 24, 60);
  }
  u->screen_width(width);
  u->screen_lines(lines);
  a()->sess().num_screen_lines(lines);

  const int usernum = FinalizeSixelNewUserAccount();
  if (usernum <= 0) {
    *error_out = "Error saving new user account.";
    return false;
  }
  return true;
}

// Runs the interactive dynamic New User registration card.
// Returns:
//   logged_in: account created & ready to enter BBS
//   hangup: caller disconnected
//   fallback_to_stock: caller clicked [ Back to Log On ] or pressed Esc (return to Log On card)
SixelLogonResult RunSixelNewUserCard(SixelLogonTheme theme) {
  const auto& pal = GetSixelLogonPalette(theme);
  const auto& nc = a()->config()->newuser_config();
  const auto specs = BuildNewUserFields(nc, CurrentPasswordMaxLen());
  const auto pages = PaginateNewUserFields(specs);
  std::vector<std::string> values(specs.size());

  const auto caps = a()->sess().terminal_caps();
  const auto cell = ResolveSixelLogonCellSize(caps);
  const int cell_w = cell.width;
  const int cell_h = cell.height;
  const auto canvas = ResolveSixelLogonCanvas(caps);

  int page_idx = 0;
  // Focus index within current page: 0..page.fields.size()-1 are fields,
  // page.fields.size() is primary button, page.fields.size()+1 is secondary button.
  int focus = 0;
  std::string status_msg;

  auto global_index_of = [&](int p_idx, int local_idx) -> int {
    int offset = 0;
    for (int i = 0; i < p_idx; ++i) {
      offset += static_cast<int>(pages[static_cast<size_t>(i)].fields.size());
    }
    return offset + local_idx;
  };

  auto draw_page = [&]() {
    const auto& page = pages[static_cast<size_t>(page_idx)];
    const std::string sub =
        pages.size() > 1
            ? fmt::format("New User Registration  -  Page {} of {}", page_idx + 1, pages.size())
            : "New User Registration";
    const auto sixel = RenderNewUserCardSixel(theme, a()->config()->system_name(), sub, page,
                                              cell_w, cell_h, canvas.width, canvas.height);
    SendRawRemote(kBeginSixelCard);
    SendRawRemote(sixel);
    SendRawRemote(kEndSixelCard);

    for (size_t i = 0; i < page.fields.size(); ++i) {
      const auto& fp = page.fields[i];
      const std::string lbl = fp.spec.required ? (fp.spec.label + " *") : fp.spec.label;
      DrawOverlayText(fp.label_row, fp.rect.col, fp.rect.width, lbl, pal.label_fg, pal.card_bg);
      const auto gidx = static_cast<size_t>(global_index_of(page_idx, static_cast<int>(i)));
      const auto ph = VisibleNewUserPlaceholder(fp.spec.id, values[gidx], nc,
                                                CurrentPasswordMinLen());
      DrawInputField(fp.rect, values[gidx], fp.spec.masked, focus == static_cast<int>(i), pal, ph);
    }

    const bool is_last = (page_idx + 1 == static_cast<int>(pages.size()));
    const int n_fields = static_cast<int>(page.fields.size());
    DrawButton(page.btn_primary, is_last ? "[ Create Account ]" : "[ Next -> ]", true,
               focus == n_fields, pal);
    DrawButton(page.btn_secondary, page_idx == 0 ? "[ Back to Log On ]" : "[ <- Previous ]",
               false, focus == n_fields + 1, pal);
    DrawOverlayText(page.status_line.row, page.status_line.col, page.status_line.width,
                    status_msg, pal.error_fg, pal.card_bg, true, true);
    DrawOverlayText(page.hint_line.row, page.hint_line.col, page.hint_line.width,
                    NewUserCardFooterText(), pal.hint_fg,
                    pal.card_bg, false, true);

    if (focus < n_fields) {
      const auto gidx = static_cast<size_t>(global_index_of(page_idx, focus));
      PlaceCursorInField(page.fields[static_cast<size_t>(focus)].rect, values[gidx]);
    } else {
      SendRawRemote("\x1b[?25l");
    }
  };

  auto refresh_controls = [&]() {
    // Hide the cursor while the fields repaint so it does not sweep to the
    // right edge of the box before being placed after the typed text.
    SendRawRemote("\x1b[?25l");
    const auto& page = pages[static_cast<size_t>(page_idx)];
    const int n_fields = static_cast<int>(page.fields.size());
    for (int i = 0; i < n_fields; ++i) {
      const auto gidx = static_cast<size_t>(global_index_of(page_idx, i));
      const auto& fspec = page.fields[static_cast<size_t>(i)].spec;
      const auto ph = VisibleNewUserPlaceholder(fspec.id, values[gidx], nc,
                                                CurrentPasswordMinLen());
      DrawInputField(page.fields[static_cast<size_t>(i)].rect, values[gidx],
                     fspec.masked, focus == i, pal, ph);
    }
    const bool is_last = (page_idx + 1 == static_cast<int>(pages.size()));
    DrawButton(page.btn_primary, is_last ? "[ Create Account ]" : "[ Next -> ]", true,
               focus == n_fields, pal);
    DrawButton(page.btn_secondary, page_idx == 0 ? "[ Back to Log On ]" : "[ <- Previous ]",
               false, focus == n_fields + 1, pal);
    DrawOverlayText(page.status_line.row, page.status_line.col, page.status_line.width,
                    status_msg, pal.error_fg, pal.card_bg, true, true);
    if (focus < n_fields) {
      const auto gidx = static_cast<size_t>(global_index_of(page_idx, focus));
      PlaceCursorInField(page.fields[static_cast<size_t>(focus)].rect, values[gidx]);
    } else {
      SendRawRemote("\x1b[?25l");
    }
  };

  auto focus_field_by_id = [&](NewUserFieldId id) {
    for (int p = 0; p < static_cast<int>(pages.size()); ++p) {
      const auto& pg = pages[static_cast<size_t>(p)];
      for (int i = 0; i < static_cast<int>(pg.fields.size()); ++i) {
        if (pg.fields[static_cast<size_t>(i)].spec.id == id) {
          const bool changed_page = (p != page_idx);
          page_idx = p;
          focus = i;
          if (changed_page) {
            draw_page();
          } else {
            refresh_controls();
          }
          return;
        }
      }
    }
  };

  auto submit_account = [&]() -> bool {
    status_msg.clear();
    if (const auto err = ValidateNewUserFields(specs, values, nc, CurrentPasswordMinLen(),
                                               CurrentPasswordMaxLen());
        err) {
      status_msg = err->message;
      focus_field_by_id(err->field);
      return false;
    }

    // Live BBS checks: reserved/duplicate/trashcan handle and password policy.
    const std::string handle_upper = ToStringUpperCase(StringTrim(values[0]));
    Trashcan trashcan(*a()->config());
    if (handle_upper == "NEW" || handle_upper == "SYSOP" || trashcan.IsTrashName(handle_upper) ||
        finduser(handle_upper) != 0) {
      status_msg = "That handle is already taken or not allowed.";
      focus_field_by_id(NewUserFieldId::handle);
      return false;
    }

#if WWIV_HAS_USER_PASSWORD_HASH
    for (size_t i = 0; i < specs.size(); ++i) {
      if (specs[i].id == NewUserFieldId::password) {
        const auto errs = password_policy_errors(a()->password_policy(), values[i]);
        if (!errs.empty()) {
          status_msg = errs.front();
          focus_field_by_id(NewUserFieldId::password);
          return false;
        }
      }
    }
#endif

    std::string commit_err;
    if (!CommitSixelNewUser(specs, values, &commit_err)) {
      status_msg = commit_err;
      refresh_controls();
      return false;
    }
    return true;
  };

  write_inst(INST_LOC_NEWUSER, 0, INST_FLAGS_NONE);
  draw_page();

  while (!a()->sess().hangup()) {
    const int key = bin.bgetch_event(Input::numlock_status_t::NUMBERS);
    if (a()->sess().hangup() || key == 0) {
      return SixelLogonResult::hangup;
    }
    const auto& page = pages[static_cast<size_t>(page_idx)];
    const int n_fields = static_cast<int>(page.fields.size());
    const int total_controls = n_fields + 2;

    if (key == GET_OUT) {
      return SixelLogonResult::fallback_to_stock;
    }
    if (key == COMMAND_MOUSE) {
      const auto ev = bin.last_mouse_event();
      if (!is_left_button_press(ev)) {
        continue;
      }
      const auto hit = HitTestNewUserPage(page, ev.x, ev.y);
      if (hit.kind == NewUserHitKind::field) {
        focus = hit.field_index;
        refresh_controls();
      } else if (hit.kind == NewUserHitKind::btn_primary) {
        if (page_idx + 1 < static_cast<int>(pages.size())) {
          ++page_idx;
          focus = 0;
          draw_page();
        } else if (submit_account()) {
          return SixelLogonResult::logged_in;
        }
      } else if (hit.kind == NewUserHitKind::btn_secondary) {
        if (page_idx > 0) {
          --page_idx;
          focus = 0;
          draw_page();
        } else {
          return SixelLogonResult::fallback_to_stock;
        }
      }
      continue;
    }

    if (key == TAB || key == COMMAND_DOWN) {
      focus = (focus + 1) % total_controls;
      refresh_controls();
      continue;
    }
    if (key == COMMAND_UP) {
      focus = (focus + total_controls - 1) % total_controls;
      refresh_controls();
      continue;
    }
    if (key == EXECUTE) {
      if (focus < n_fields - 1) {
        ++focus;
        refresh_controls();
      } else if (focus == n_fields - 1 || focus == n_fields) {
        if (page_idx + 1 < static_cast<int>(pages.size())) {
          ++page_idx;
          focus = 0;
          draw_page();
        } else if (submit_account()) {
          return SixelLogonResult::logged_in;
        }
      } else if (focus == n_fields + 1) {
        if (page_idx > 0) {
          --page_idx;
          focus = 0;
          draw_page();
        } else {
          return SixelLogonResult::fallback_to_stock;
        }
      }
      continue;
    }

    if (focus < n_fields) {
      const auto gidx = static_cast<size_t>(global_index_of(page_idx, focus));
      const auto& spec = page.fields[static_cast<size_t>(focus)].spec;
      auto& val = values[gidx];
      if (key == BACKSPACE || key == COMMAND_DELETE) {
        if (!val.empty()) {
          val.pop_back();
          status_msg.clear();
          refresh_controls();
        }
      } else if (key >= 32 && key <= 126) {
        if (static_cast<int>(val.size()) < spec.max_len) {
          char ch = static_cast<char>(key);
          if (spec.uppercase) {
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
          }
          val.push_back(ch);
          status_msg.clear();
          refresh_controls();
        }
      }
    }
  }
  return SixelLogonResult::hangup;
}

} // namespace

// SyncTERM fonts are whole pixels, so its text area divides evenly by its
// rows and columns. If it doesn't, the grid doesn't describe that text area,
// for example 640x400 (80x25) divided by 24 rows.
bool SyncTermTextAreaMismatch(const TerminalCaps& caps) noexcept {
  return caps.cterm_version > 0 && caps.text_area_width_px > 0 &&
         caps.text_area_height_px > 0 && caps.screen_cols > 0 && caps.screen_rows > 0 &&
         (caps.text_area_width_px % caps.screen_cols != 0 ||
          caps.text_area_height_px % caps.screen_rows != 0);
}

CellSize ResolveSixelLogonCellSize(const TerminalCaps& caps) {
  if (!SyncTermTextAreaMismatch(caps) &&
      PlausibleCellSize(caps.cell_width_px, caps.cell_height_px)) {
    return CellSize{caps.cell_width_px, caps.cell_height_px};
  }
  if (caps.cterm_version > 0) {
    // SyncTERM: its VGA font is 8x16, not the VT340's 10x20. Drawing the card
    // at 10x20 puts every box right of and below the ANSI text placed in it,
    // and makes the 80x24 image larger than the screen, which scrolls it.
    return CellSize{kSyncTermCellWidth, kSyncTermCellHeight};
  }
  return CellSize{kDefaultCellWidth, kDefaultCellHeight};
}

SixelCanvasSize ResolveSixelLogonCanvas(const TerminalCaps& caps) {
  const auto cell = ResolveSixelLogonCellSize(caps);
  SixelCanvasSize canvas{kGridCols * cell.width, kGridRows * cell.height};
  // Prefer the text area's pixel size. CSI 16 t reports whole pixels, and a
  // fractional cell (common in xterm.js) rounded to an integer drifts by up to
  // half a pixel per column, which leaves the ANSI fill short of the Sixel
  // border toward the right side of the card.
  if (caps.text_area_width_px > 0 && caps.screen_cols > 0 && caps.text_area_height_px > 0 &&
      caps.screen_rows > 0) {
    // SyncTERM fonts are whole pixels. If its text area doesn't divide evenly
    // by the grid, the grid doesn't describe that text area (for example
    // 640x400 from 80x25 with 24 rows), so keep the cell-size canvas.
    const bool syncterm_mismatch = SyncTermTextAreaMismatch(caps);
    const int w = static_cast<int>(std::lround(
        static_cast<double>(kGridCols) * caps.text_area_width_px / caps.screen_cols));
    const int h = static_cast<int>(std::lround(
        static_cast<double>(kGridRows) * caps.text_area_height_px / caps.screen_rows));
    if (!syncterm_mismatch && PlausibleCanvas(w, h)) {
      canvas.width = w;
      canvas.height = h;
    }
  }
  return canvas;
}

SixelLogonTheme ParseSixelLogonTheme(std::string_view name) {
  const auto lower = ToStringLowerCase(StringTrim(std::string(name)));
  if (lower == "amber") {
    return SixelLogonTheme::amber;
  }
  if (lower == "green") {
    return SixelLogonTheme::green;
  }
  if (lower == "midnight") {
    return SixelLogonTheme::midnight;
  }
  if (lower == "retro") {
    return SixelLogonTheme::retro;
  }
  return SixelLogonTheme::slate;
}

const SixelLogonPalette& GetSixelLogonPalette(SixelLogonTheme theme) {
  switch (theme) {
  case SixelLogonTheme::amber:
    return kAmberPalette;
  case SixelLogonTheme::green:
    return kGreenPalette;
  case SixelLogonTheme::midnight:
    return kMidnightPalette;
  case SixelLogonTheme::retro:
    return kRetroPalette;
  case SixelLogonTheme::slate:
  default:
    return kSlatePalette;
  }
}

LogonCardLayout BuildLogonCardLayout(bool show_sysop_password) {
  LogonCardLayout l;
  l.card = {14, 3, 54, 19};
  l.header = {14, 3, 54, 4};
  l.handle_label_row = 8;
  l.handle_field = {19, 9, 44, 1};
  l.password_label_row = 11;
  l.password_field = {19, 12, 44, 1};
  l.show_sysop_password = show_sysop_password;
  if (show_sysop_password) {
    l.sysop_label_row = 14;
    l.sysop_password_field = CellRect{19, 15, 44, 1};
    l.btn_logon = {21, 17, 18, 1};
    l.btn_newuser = {42, 17, 18, 1};
    l.status_line = {15, 19, 52, 1};
  } else {
    l.btn_logon = {21, 15, 18, 1};
    l.btn_newuser = {42, 15, 18, 1};
    l.status_line = {15, 18, 52, 1};
  }
  l.hint_line = {15, 20, 52, 1};
  return l;
}

std::optional<LogonControlId> HitTestLogonCard(const LogonCardLayout& layout, int col, int row) {
  if (layout.handle_field.contains(col, row)) {
    return LogonControlId::handle;
  }
  if (layout.password_field.contains(col, row)) {
    return LogonControlId::password;
  }
  if (layout.sysop_password_field && layout.sysop_password_field->contains(col, row)) {
    return LogonControlId::sysop_password;
  }
  if (layout.btn_logon.contains(col, row)) {
    return LogonControlId::btn_logon;
  }
  if (layout.btn_newuser.contains(col, row)) {
    return LogonControlId::btn_newuser;
  }
  return std::nullopt;
}

std::vector<NewUserFieldSpec> BuildNewUserFields(const newuser_config_t& nc, int max_password_len) {
  const int pw_max = std::clamp(max_password_len, 8, 64);
  std::vector<NewUserFieldSpec> out;
  out.push_back({NewUserFieldId::handle, "Handle / Alias", true, false, true, 30});
  if (nc.use_real_name != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::real_name, "Real Name",
                   nc.use_real_name == newuser_item_type_t::required, false, false, 20});
  }
  out.push_back({NewUserFieldId::password, "Password", true, true, false, pw_max});
  out.push_back({NewUserFieldId::confirm_password, "Confirm Password", true, true, false, pw_max});
  if (nc.use_email_address != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::email, "Email Address",
                   nc.use_email_address == newuser_item_type_t::required, false, false, 44});
  }
  if (nc.use_address_city_state != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::city_state, "City, ST",
                   nc.use_address_city_state == newuser_item_type_t::required, false, false, 34});
  }
  if (nc.use_address_street != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::street, "Street Address",
                   nc.use_address_street == newuser_item_type_t::required, false, false, 30});
  }
  if (nc.use_address_zipcode != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::zipcode, "Zip / Postal Code",
                   nc.use_address_zipcode == newuser_item_type_t::required, false, true, 10});
  }
  if (nc.use_address_country != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::country, "Country",
                   nc.use_address_country == newuser_item_type_t::required, false, true, 3});
  }
  if (nc.use_voice_phone != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::voice_phone, "Voice Phone",
                   nc.use_voice_phone == newuser_item_type_t::required, false, false, 12});
  }
  if (nc.use_data_phone != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::data_phone, "Data Phone",
                   nc.use_data_phone == newuser_item_type_t::required, false, false, 12});
  }
  if (nc.use_birthday != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::birthday, "Birthday (MM/DD/YY)",
                   nc.use_birthday == newuser_item_type_t::required, false, false, 10});
  }
  if (nc.use_gender != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::gender, "Gender (M/F/N)",
                   nc.use_gender == newuser_item_type_t::required, false, true, 1});
  }
  if (nc.use_callsign != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::callsign, "Callsign",
                   nc.use_callsign == newuser_item_type_t::required, false, true, 6});
  }
  if (nc.use_computer_type != newuser_item_type_t::unused) {
    out.push_back({NewUserFieldId::computer_type, "Computer Type #",
                   nc.use_computer_type == newuser_item_type_t::required, false, false, 2});
  }
  return out;
}

std::vector<NewUserPageLayout> PaginateNewUserFields(const std::vector<NewUserFieldSpec>& fields) {
  constexpr size_t kPerPage = 6;
  const int total_pages = std::max(1, static_cast<int>((fields.size() + kPerPage - 1) / kPerPage));
  std::vector<NewUserPageLayout> pages;
  pages.reserve(static_cast<size_t>(total_pages));

  for (int p = 0; p < total_pages; ++p) {
    NewUserPageLayout page;
    page.card = {6, 2, 70, 22};
    page.header = {6, 2, 70, 4};
    page.btn_primary = {16, 17, 22, 1};
    page.btn_secondary = {43, 17, 22, 1};
    page.status_line = {10, 19, 62, 1};
    page.hint_line = {10, 21, 62, 1};
    page.page_index = p;
    page.total_pages = total_pages;

    const size_t start = static_cast<size_t>(p) * kPerPage;
    const size_t end = std::min(fields.size(), start + kPerPage);
    for (size_t i = start; i < end; ++i) {
      const int local = static_cast<int>(i - start);
      const int row_slot = local / 2;
      const int col_slot = local % 2;
      const int label_row = 7 + row_slot * 3;
      const int input_row = 8 + row_slot * 3;
      const int input_col = (col_slot == 0) ? 10 : 43;
      page.fields.push_back({fields[i], label_row, CellRect{input_col, input_row, 29, 1}});
    }
    pages.push_back(std::move(page));
  }
  return pages;
}

NewUserHitResult HitTestNewUserPage(const NewUserPageLayout& layout, int col, int row) {
  for (size_t i = 0; i < layout.fields.size(); ++i) {
    if (layout.fields[i].rect.contains(col, row)) {
      return {NewUserHitKind::field, static_cast<int>(i)};
    }
  }
  if (layout.btn_primary.contains(col, row)) {
    return {NewUserHitKind::btn_primary, -1};
  }
  if (layout.btn_secondary.contains(col, row)) {
    return {NewUserHitKind::btn_secondary, -1};
  }
  return {};
}

std::optional<NewUserValidationError> ValidateNewUserFields(
    const std::vector<NewUserFieldSpec>& specs,
    const std::vector<std::string>& values,
    const newuser_config_t& nc,
    int min_password_len,
    int max_password_len) {
  std::string pw;
  for (size_t i = 0; i < specs.size(); ++i) {
    const std::string raw = (i < values.size()) ? values[i] : "";
    const std::string trimmed = StringTrim(raw);
    const auto& spec = specs[i];

    if (spec.id == NewUserFieldId::password) {
      pw = raw;
      if (raw.empty()) {
        return NewUserValidationError{spec.id, "Password is required."};
      }
      if (static_cast<int>(raw.size()) < min_password_len) {
        return NewUserValidationError{
            spec.id, fmt::format("Password must be at least {} characters.", min_password_len)};
      }
      if (static_cast<int>(raw.size()) > max_password_len) {
        return NewUserValidationError{
            spec.id, fmt::format("Password must be at most {} characters.", max_password_len)};
      }
      continue;
    }

    if (spec.id == NewUserFieldId::confirm_password) {
      if (raw != pw) {
        return NewUserValidationError{spec.id, "Passwords do not match."};
      }
      continue;
    }

    if (spec.required && trimmed.empty()) {
      return NewUserValidationError{spec.id, fmt::format("{} is required.", spec.label)};
    }

    if (spec.id == NewUserFieldId::real_name && !trimmed.empty() &&
        nc.first_last_name_required == newuser_item_type_t::required &&
        !HasFirstAndLast(trimmed)) {
      return NewUserValidationError{spec.id, "Please enter both first and last name."};
    }

    if (spec.id == NewUserFieldId::email && !trimmed.empty() && !LooksLikeEmail(trimmed)) {
      return NewUserValidationError{spec.id, "Please enter a valid email address."};
    }

    if (spec.id == NewUserFieldId::birthday && !trimmed.empty() && !LooksLikeBirthday(trimmed)) {
      return NewUserValidationError{spec.id, "Enter birthday as MM/DD/YY."};
    }

    if (spec.id == NewUserFieldId::gender && !trimmed.empty()) {
      const char g = static_cast<char>(std::toupper(static_cast<unsigned char>(trimmed[0])));
      if (g != 'M' && g != 'F' && g != 'N') {
        return NewUserValidationError{spec.id, "Gender must be M, F, or N."};
      }
    }
  }
  return std::nullopt;
}

std::string_view LogonCardFooterText() noexcept {
  return "Tab: Next  Enter: Submit  Click: Select  Esc: Quit";
}

std::string_view NewUserCardFooterText() noexcept {
  return "* Required   Tab: Next   Enter: Continue   Esc: Back";
}

std::string_view SysopPasswordPromptText() noexcept {
  return "Enter System Password (SY) for sysop logon.";
}

std::string NewUserFieldPlaceholder(NewUserFieldId id, const newuser_config_t& nc,
                                    int min_password_len) {
  switch (id) {
  case NewUserFieldId::real_name:
    return nc.first_last_name_required == newuser_item_type_t::required ? "First and last name"
                                                                       : "Your real name";
  case NewUserFieldId::password:
    return fmt::format("At least {} characters", std::max(1, min_password_len));
  case NewUserFieldId::email:
    return "you@example.com";
  case NewUserFieldId::city_state:
    return "e.g. Springfield, VA";
  case NewUserFieldId::birthday:
    return "MM/DD/YY";
  case NewUserFieldId::voice_phone:
  case NewUserFieldId::data_phone:
    return "XXX-XXX-XXXX";
  case NewUserFieldId::gender:
    return "M / F / N";
  case NewUserFieldId::zipcode:
    return "12345";
  case NewUserFieldId::callsign:
    return "e.g. W1AW";
  case NewUserFieldId::handle:
  case NewUserFieldId::confirm_password:
  case NewUserFieldId::street:
  case NewUserFieldId::country:
  case NewUserFieldId::computer_type:
  default:
    return {};
  }
}

std::string VisibleNewUserPlaceholder(NewUserFieldId id, std::string_view value,
                                      const newuser_config_t& nc, int min_password_len) {
  if (!value.empty()) {
    return {};
  }
  return NewUserFieldPlaceholder(id, nc, min_password_len);
}

int InputFieldCursorColumn(const CellRect& field, std::string_view value) noexcept {
  const int inner_w = std::max(1, field.width - 2);
  const int cursor_off = std::min(static_cast<int>(value.size()), inner_w);
  return field.col + 1 + cursor_off;
}

// Smallest scale, relative to the logo's own pixels, that is still readable.
constexpr double kMinLogoScale = 0.5;

struct LogoFit {
  double scale{0.0};
  int width{0};
  int height{0};
  int x{0};
  int y{0};
};

// Fits the logo in the space above the card. Uses 2x or 1x when that fits,
// otherwise scales down to the available space. scale stays 0 if the logo
// would be smaller than kMinLogoScale.
LogoFit FitSixelLogonLogo(const LogonCardLayout& layout, const CardGeometry& g) {
  LogoFit fit;
  const auto& logo = GetSixelLogonLogo();
  if (logo.width <= 0 || logo.height <= 0) {
    return fit;
  }
  const int card_top = g.RowY(layout.card.row - 1);
  const int pad_top = std::max(2, g.cell_h / 8);
  const int gap = std::max(3, g.cell_h / 4);
  const int margin_x = std::max(4, g.cell_w);
  const int avail_h = card_top - pad_top - gap;
  const int avail_w = g.canvas_w - 2 * margin_x;
  if (avail_h <= 0 || avail_w <= 0) {
    return fit;
  }
  const double fit_scale = std::min(static_cast<double>(avail_w) / logo.width,
                                    static_cast<double>(avail_h) / logo.height);
  double scale = fit_scale;
  if (fit_scale >= 2.0) {
    scale = 2.0;
  } else if (fit_scale >= 1.0) {
    scale = 1.0;
  }
  if (scale < kMinLogoScale) {
    return fit;
  }
  fit.scale = scale;
  fit.width = std::max(1, static_cast<int>(std::lround(logo.width * scale)));
  fit.height = std::max(1, static_cast<int>(std::lround(logo.height * scale)));
  fit.x = (g.canvas_w - fit.width) / 2;
  const int band_bottom = card_top - gap;
  fit.y = pad_top + std::max(0, (band_bottom - pad_top - fit.height) / 2);
  return fit;
}

// Draws the logo, centered above the card. Transparent pixels are left as the
// theme background, so the logo's black background never shows as a box.
// Integer scales copy pixels; smaller scales average the source pixels that
// fall under each output pixel, weighted by how much of them is opaque.
void DrawSixelLogonLogo(rgb_image_t& img, const LogonCardLayout& layout, const CardGeometry& g) {
  const auto fit = FitSixelLogonLogo(layout, g);
  if (fit.scale <= 0.0) {
    return;
  }
  const auto& logo = GetSixelLogonLogo();
  const size_t pixels = static_cast<size_t>(logo.width) * static_cast<size_t>(logo.height);
  if (logo.opaque.size() != pixels || logo.rgb.size() != pixels * 3u) {
    return;
  }
  const bool integer_scale = fit.scale >= 1.0 && fit.scale == std::floor(fit.scale);
  for (int dy = 0; dy < fit.height; ++dy) {
    for (int dx = 0; dx < fit.width; ++dx) {
      if (integer_scale) {
        const int s = static_cast<int>(fit.scale);
        const int sx = std::min(logo.width - 1, dx / s);
        const int sy = std::min(logo.height - 1, dy / s);
        const size_t si = static_cast<size_t>(sy) * logo.width + sx;
        if (logo.opaque[si]) {
          PutPixel(img, fit.x + dx, fit.y + dy,
                   {logo.rgb[si * 3], logo.rgb[si * 3 + 1], logo.rgb[si * 3 + 2]});
        }
        continue;
      }
      const int sx0 = dx * logo.width / fit.width;
      const int sx1 = std::max(sx0 + 1, (dx + 1) * logo.width / fit.width);
      const int sy0 = dy * logo.height / fit.height;
      const int sy1 = std::max(sy0 + 1, (dy + 1) * logo.height / fit.height);
      int sum_r = 0;
      int sum_g = 0;
      int sum_b = 0;
      int opaque = 0;
      int total = 0;
      for (int sy = sy0; sy < sy1 && sy < logo.height; ++sy) {
        for (int sx = sx0; sx < sx1 && sx < logo.width; ++sx) {
          const size_t si = static_cast<size_t>(sy) * logo.width + sx;
          ++total;
          if (logo.opaque[si]) {
            ++opaque;
            sum_r += logo.rgb[si * 3];
            sum_g += logo.rgb[si * 3 + 1];
            sum_b += logo.rgb[si * 3 + 2];
          }
        }
      }
      // Keep edge pixels that are at least half covered, so the outline stays solid.
      if (opaque > 0 && opaque * 2 >= total) {
        PutPixel(img, fit.x + dx, fit.y + dy,
                 {static_cast<uint8_t>(sum_r / opaque), static_cast<uint8_t>(sum_g / opaque),
                  static_cast<uint8_t>(sum_b / opaque)});
      }
    }
  }
}

void OffsetLogonCardLayout(LogonCardLayout& layout, int row_shift) {
  if (row_shift == 0) {
    return;
  }
  const auto move = [row_shift](CellRect& r) { r.row += row_shift; };
  move(layout.card);
  move(layout.header);
  move(layout.handle_field);
  move(layout.password_field);
  if (layout.sysop_password_field) {
    move(*layout.sysop_password_field);
  }
  move(layout.btn_logon);
  move(layout.btn_newuser);
  move(layout.status_line);
  move(layout.hint_line);
  layout.handle_label_row += row_shift;
  layout.password_label_row += row_shift;
  layout.sysop_label_row += row_shift;
}

SixelLogonLogoPlan PlanSixelLogonLogo(const LogonCardLayout& layout, int cell_width_px,
                                      int cell_height_px, int canvas_width_px,
                                      int canvas_height_px) {
  SixelLogonLogoPlan plan;
  if (!PlausibleCellSize(cell_width_px, cell_height_px)) {
    cell_width_px = kDefaultCellWidth;
    cell_height_px = kDefaultCellHeight;
  }
  if (!PlausibleCanvas(canvas_width_px, canvas_height_px)) {
    canvas_width_px = 0;
    canvas_height_px = 0;
  }
  const auto g = MakeCardGeometry(cell_width_px, cell_height_px, canvas_width_px, canvas_height_px);
  const int card_bottom = layout.card.row + layout.card.height - 1;
  const int max_shift = std::max(0, kGridRows - card_bottom);
  double best_scale = 0.0;
  for (int shift = 0; shift <= max_shift; ++shift) {
    auto moved = layout;
    OffsetLogonCardLayout(moved, shift);
    const double scale = FitSixelLogonLogo(moved, g).scale;
    if (scale > best_scale + 0.001) {
      best_scale = scale;
      plan.show = true;
      plan.row_shift = shift;
    }
  }
  return plan;
}

std::string RenderLogonCardSixel(SixelLogonTheme theme, std::string_view system_name,
                                 std::string_view subtitle, const LogonCardLayout& layout,
                                 int cell_width_px, int cell_height_px, int canvas_width_px,
                                 int canvas_height_px, bool show_logo) {
  if (!PlausibleCellSize(cell_width_px, cell_height_px)) {
    cell_width_px = kDefaultCellWidth;
    cell_height_px = kDefaultCellHeight;
  }
  if (!PlausibleCanvas(canvas_width_px, canvas_height_px)) {
    canvas_width_px = 0;
    canvas_height_px = 0;
  }
  const auto g = MakeCardGeometry(cell_width_px, cell_height_px, canvas_width_px, canvas_height_px);
  const auto& pal = GetSixelLogonPalette(theme);
  const std::string key = fmt::format("logon|{}|{}x{}|{}x{}|{}|{}|{}|{}|{}", pal.name,
                                      cell_width_px, cell_height_px, g.canvas_w, g.canvas_h,
                                      layout.card.row, layout.show_sysop_password ? 1 : 0,
                                      system_name, subtitle, show_logo ? 1 : 0);
  return LookupOrStoreCache(key, [&]() {
    auto img = CreateBackgroundCanvas(pal, g);
    DrawCardBase(img, pal, layout.card, layout.header, system_name, subtitle, g);
    if (show_logo) {
      DrawSixelLogonLogo(img, layout, g);
    }
    DrawInputWell(img, pal, layout.handle_field, g);
    DrawInputWell(img, pal, layout.password_field, g);
    if (layout.sysop_password_field) {
      DrawInputWell(img, pal, *layout.sysop_password_field, g);
    }
    DrawButtonWell(img, pal, layout.btn_logon, true, g);
    DrawButtonWell(img, pal, layout.btn_newuser, false, g);
    return EncodeImageAsSixel(img, img.width, img.height);
  });
}

std::string RenderNewUserCardSixel(SixelLogonTheme theme, std::string_view system_name,
                                   std::string_view subtitle, const NewUserPageLayout& layout,
                                   int cell_width_px, int cell_height_px, int canvas_width_px,
                                   int canvas_height_px) {
  if (!PlausibleCellSize(cell_width_px, cell_height_px)) {
    cell_width_px = kDefaultCellWidth;
    cell_height_px = kDefaultCellHeight;
  }
  if (!PlausibleCanvas(canvas_width_px, canvas_height_px)) {
    canvas_width_px = 0;
    canvas_height_px = 0;
  }
  const auto g = MakeCardGeometry(cell_width_px, cell_height_px, canvas_width_px, canvas_height_px);
  const auto& pal = GetSixelLogonPalette(theme);
  std::string sig;
  for (const auto& f : layout.fields) {
    sig += fmt::format("{},{},{};", f.rect.col, f.rect.row, f.rect.width);
  }
  const std::string key = fmt::format("newuser|{}|{}x{}|{}x{}|{}/{}|{}|{}|{}", pal.name, cell_width_px,
                                      cell_height_px, g.canvas_w, g.canvas_h, layout.page_index,
                                      layout.total_pages,
                                      system_name, subtitle, sig);
  return LookupOrStoreCache(key, [&]() {
    auto img = CreateBackgroundCanvas(pal, g);
    DrawCardBase(img, pal, layout.card, layout.header, system_name, subtitle, g);
    for (const auto& f : layout.fields) {
      DrawInputWell(img, pal, f.rect, g);
    }
    DrawButtonWell(img, pal, layout.btn_primary, true, g);
    DrawButtonWell(img, pal, layout.btn_secondary, false, g);
    return EncodeImageAsSixel(img, img.width, img.height);
  });
}

void ClearSixelLogonCardCache() {
  std::lock_guard<std::mutex> lock(g_cache_mutex);
  g_sixel_cache.clear();
}

size_t SixelLogonCardCacheSize() {
  std::lock_guard<std::mutex> lock(g_cache_mutex);
  return g_sixel_cache.size();
}

bool ShouldUseSixelLogonUi() {
  if (!a()->sess().incom() || !a()->sess().ok_modem_stuff() || !a()->sess().sixel_enabled()) {
    return false;
  }
  const IniFile ini(FilePath(a()->bbspath(), WWIV_INI),
                    {StrCat("WWIV-", a()->sess().instance_number()), INI_TAG});
  if (ini.IsOpen() && !ini.value<bool>("SIXEL_LOGON_UI", true)) {
    return false;
  }
  return true;
}

SixelLogonResult RunSixelLogonUi(int ansi_status) {
  if (ansi_status <= 0 || !ShouldUseSixelLogonUi()) {
    return SixelLogonResult::fallback_to_stock;
  }

  const auto theme = LoadConfiguredTheme();
  const bool logo_enabled = LoadConfiguredLogo();
  const auto& pal = GetSixelLogonPalette(theme);
  const auto caps = a()->sess().terminal_caps();
  const auto cell = ResolveSixelLogonCellSize(caps);
  const int cell_w = cell.width;
  const int cell_h = cell.height;
  const auto canvas = ResolveSixelLogonCanvas(caps);

  const std::string subtitle =
      fmt::format("WWIV {}  -  Node {}", short_version(), a()->sess().instance_number());

  // Enable SGR mouse reporting for the life of the Log On / New User cards.
  ScopedMouseReporting mouse_guard(bout, bin);
  auto restore_screen = finally([] {
    if (!a()->sess().hangup()) {
      SendRawRemote("\x1b[?80l\x1b[0m\x1b[?25h\x1b[2J\x1b[H");
    }
  });

  std::string handle;
  std::string password;
  if (auto* io = bout.remoteIO(); io != nullptr) {
    handle = ToStringUpperCase(io->remote_info().username);
    password = io->remote_info().password;
  }
  std::string sysop_pw;
  bool show_sysop_pw = false;
  int failed_attempts = 0;
  std::string status_msg;

  // Focus starts immediately in Handle (or Password if SSH pre-filled Handle).
  LogonControlId focus = handle.empty() ? LogonControlId::handle : LogonControlId::password;

  // The logo plan depends only on the card size and the canvas, so it is the
  // same with or without the System Password field.
  SixelLogonLogoPlan logo_plan;
  if (logo_enabled) {
    logo_plan = PlanSixelLogonLogo(BuildLogonCardLayout(false), cell_w, cell_h, canvas.width,
                                   canvas.height);
  }

  auto layout = BuildLogonCardLayout(show_sysop_pw);
  OffsetLogonCardLayout(layout, logo_plan.row_shift);

  auto draw_full_card = [&]() {
    layout = BuildLogonCardLayout(show_sysop_pw);
    OffsetLogonCardLayout(layout, logo_plan.row_shift);
    const auto sixel = RenderLogonCardSixel(theme, a()->config()->system_name(), subtitle, layout,
                                            cell_w, cell_h, canvas.width, canvas.height,
                                            logo_plan.show);
    SendRawRemote(kBeginSixelCard);
    SendRawRemote(sixel);
    SendRawRemote(kEndSixelCard);

    DrawOverlayText(layout.handle_label_row, layout.handle_field.col, layout.handle_field.width,
                    "Handle or User #", pal.label_fg, pal.card_bg);
    DrawOverlayText(layout.password_label_row, layout.password_field.col,
                    layout.password_field.width, "Password", pal.label_fg, pal.card_bg);
    if (show_sysop_pw && layout.sysop_password_field) {
      DrawOverlayText(layout.sysop_label_row, layout.sysop_password_field->col,
                      layout.sysop_password_field->width, "System Password (SY)", pal.accent,
                      pal.card_bg, true);
    }

    DrawInputField(layout.handle_field, handle, false, focus == LogonControlId::handle, pal);
    DrawInputField(layout.password_field, password, true, focus == LogonControlId::password, pal);
    if (show_sysop_pw && layout.sysop_password_field) {
      DrawInputField(*layout.sysop_password_field, sysop_pw, true,
                     focus == LogonControlId::sysop_password, pal);
    }
    DrawButton(layout.btn_logon, show_sysop_pw ? "[ Verify SY ]" : "[ Log On ]", true,
               focus == LogonControlId::btn_logon, pal);
    DrawButton(layout.btn_newuser, show_sysop_pw ? "[ Cancel ]" : "[ New User ]", false,
               focus == LogonControlId::btn_newuser, pal);
    DrawOverlayText(layout.status_line.row, layout.status_line.col, layout.status_line.width,
                    status_msg, pal.error_fg, pal.card_bg, true, true);
    DrawOverlayText(layout.hint_line.row, layout.hint_line.col, layout.hint_line.width,
                    LogonCardFooterText(), pal.hint_fg,
                    pal.card_bg, false, true);

    if (focus == LogonControlId::handle) {
      PlaceCursorInField(layout.handle_field, handle);
    } else if (focus == LogonControlId::password) {
      PlaceCursorInField(layout.password_field, password);
    } else if (focus == LogonControlId::sysop_password && layout.sysop_password_field) {
      PlaceCursorInField(*layout.sysop_password_field, sysop_pw);
    } else {
      SendRawRemote("\x1b[?25l");
    }
  };

  auto refresh_controls = [&]() {
    // Hide the cursor while the fields repaint so it does not sweep to the
    // right edge of the box before being placed after the typed text.
    SendRawRemote("\x1b[?25l");
    DrawInputField(layout.handle_field, handle, false, focus == LogonControlId::handle, pal);
    DrawInputField(layout.password_field, password, true, focus == LogonControlId::password, pal);
    if (show_sysop_pw && layout.sysop_password_field) {
      DrawInputField(*layout.sysop_password_field, sysop_pw, true,
                     focus == LogonControlId::sysop_password, pal);
    }
    DrawButton(layout.btn_logon, show_sysop_pw ? "[ Verify SY ]" : "[ Log On ]", true,
               focus == LogonControlId::btn_logon, pal);
    DrawButton(layout.btn_newuser, show_sysop_pw ? "[ Cancel ]" : "[ New User ]", false,
               focus == LogonControlId::btn_newuser, pal);
    DrawOverlayText(layout.status_line.row, layout.status_line.col, layout.status_line.width,
                    status_msg, pal.error_fg, pal.card_bg, true, true);
    if (focus == LogonControlId::handle) {
      PlaceCursorInField(layout.handle_field, handle);
    } else if (focus == LogonControlId::password) {
      PlaceCursorInField(layout.password_field, password);
    } else if (focus == LogonControlId::sysop_password && layout.sysop_password_field) {
      PlaceCursorInField(*layout.sysop_password_field, sysop_pw);
    } else {
      SendRawRemote("\x1b[?25l");
    }
  };

  auto cycle_focus = [&](int delta) {
    std::vector<LogonControlId> order = {LogonControlId::handle, LogonControlId::password};
    if (show_sysop_pw) {
      order.push_back(LogonControlId::sysop_password);
    }
    order.push_back(LogonControlId::btn_logon);
    order.push_back(LogonControlId::btn_newuser);
    auto it = std::find(order.begin(), order.end(), focus);
    const int idx = (it == order.end()) ? 0 : static_cast<int>(std::distance(order.begin(), it));
    const int n = static_cast<int>(order.size());
    focus = order[static_cast<size_t>((idx + delta + n) % n)];
  };

  auto try_submit = [&]() -> std::optional<SixelLogonResult> {
    status_msg.clear();
    const std::string trimmed_handle = ToStringUpperCase(StringTrim(handle));
    if (trimmed_handle.empty()) {
      status_msg = "Enter your handle, user #, or click New User.";
      focus = LogonControlId::handle;
      refresh_controls();
      return std::nullopt;
    }

    if (trimmed_handle == "NEW") {
      const auto nu_res = RunSixelNewUserCard(theme);
      if (nu_res == SixelLogonResult::logged_in || nu_res == SixelLogonResult::hangup) {
        return nu_res;
      }
      handle.clear();
      password.clear();
      sysop_pw.clear();
      show_sysop_pw = false;
      focus = LogonControlId::handle;
      draw_full_card();
      return std::nullopt;
    }

    Trashcan trashcan(*a()->config());
    if (trashcan.IsTrashName(trimmed_handle)) {
      LOG(INFO) << "Trashcan name entered from IP: " << RemoteAddress()
                << "; name: " << trimmed_handle;
      hang_it_up();
      return SixelLogonResult::hangup;
    }

    const int usernum = finduser(trimmed_handle);
    if (usernum <= 0) {
      ++failed_attempts;
      if (failed_attempts >= 3) {
        return SixelLogonResult::hangup;
      }
      status_msg = "Unknown user. Check your handle or click New User.";
      focus = LogonControlId::handle;
      refresh_controls();
      return std::nullopt;
    }

    a()->sess().user_num(static_cast<uint16_t>(usernum));
    a()->ReadCurrentUser();
    read_qscn(a()->sess().user_num(), a()->sess().qsc, false);

    // finduser() already rejects deleted users; refuse deleted or inactive
    // accounts here too in case names.lst or the user record is stale.
    if (a()->user()->deleted() || a()->user()->inactive()) {
      a()->sess().user_num(0);
      ++failed_attempts;
      password.clear();
      sysop_pw.clear();
      if (show_sysop_pw) {
        show_sysop_pw = false;
        a()->reset_effective_sl();
        draw_full_card();
      }
      if (failed_attempts >= 3) {
        return SixelLogonResult::hangup;
      }
      status_msg = "Unknown user. Check your handle or click New User.";
      focus = LogonControlId::handle;
      refresh_controls();
      return std::nullopt;
    }

    if (const auto inst = user_online(a()->sess().user_num());
        inst && a()->user()->sl() < 255) {
      a()->sess().user_num(0);
      status_msg = fmt::format("You are already online on node {}.", inst.value());
      focus = LogonControlId::handle;
      refresh_controls();
      return std::nullopt;
    }

    if (a()->user()->guest_user()) {
      a()->reset_effective_sl();
      changedsl();
      return SixelLogonResult::logged_in;
    }

    a()->sess().effective_sl(a()->config()->newuser_sl());
    if (!VerifyCurrentUserPassword(password)) {
      RecordFailedLogonAttempt();
      ++failed_attempts;
      password.clear();
      sysop_pw.clear();
      if (show_sysop_pw) {
        show_sysop_pw = false;
        draw_full_card();
      }
      if (failed_attempts >= 3) {
        return SixelLogonResult::hangup;
      }
      status_msg = "Invalid password. Please try again.";
      focus = LogonControlId::password;
      refresh_controls();
      return std::nullopt;
    }

    // Sysop (#1 / SL 255) requires System Password (SY:), revealed dynamically on the card.
    if (a()->user()->sl() == 255 && a()->sess().incom()) {
      if (!show_sysop_pw) {
        show_sysop_pw = true;
        sysop_pw.clear();
        focus = LogonControlId::sysop_password;
        status_msg = std::string(SysopPasswordPromptText());
        draw_full_card();
        return std::nullopt;
      }
      if (!ConstantTimeEquals(ToStringUpperCase(sysop_pw),
                              ToStringUpperCase(a()->config()->system_password()))) {
        RecordFailedLogonAttempt();
        ++failed_attempts;
        sysop_pw.clear();
        if (failed_attempts >= 3) {
          return SixelLogonResult::hangup;
        }
        status_msg = "Invalid System Password (SY).";
        focus = LogonControlId::sysop_password;
        refresh_controls();
        return std::nullopt;
      }
    }

    a()->reset_effective_sl();
    changedsl();
    return SixelLogonResult::logged_in;
  };

  // If SSH supplied both username and password, try authenticating immediately.
  bool ssh_attempted = false;
  if (!handle.empty() && !password.empty()) {
    ssh_attempted = true;
    if (const auto res = try_submit(); res) {
      return *res;
    }
  }
  // Draw the card unless the failed SSH attempt already drew it (for example
  // when it revealed the SY: field).
  if (!ssh_attempted || !show_sysop_pw) {
    draw_full_card();
  }

  while (!a()->sess().hangup()) {
    const int key = bin.bgetch_event(Input::numlock_status_t::NUMBERS);
    if (a()->sess().hangup() || key == 0) {
      return SixelLogonResult::hangup;
    }

    if (key == GET_OUT) {
      return SixelLogonResult::hangup;
    }

    if (key == COMMAND_MOUSE) {
      const auto ev = bin.last_mouse_event();
      if (!is_left_button_press(ev)) {
        continue;
      }
      const auto hit = HitTestLogonCard(layout, ev.x, ev.y);
      if (!hit) {
        continue;
      }
      if (*hit == LogonControlId::btn_logon) {
        if (const auto res = try_submit(); res) {
          return *res;
        }
      } else if (*hit == LogonControlId::btn_newuser) {
        if (show_sysop_pw) {
          // Backing out of the SY: challenge: drop the sysop's user record
          // and the lowered effective SL, as if no logon were in progress.
          show_sysop_pw = false;
          sysop_pw.clear();
          password.clear();
          handle.clear();
          status_msg.clear();
          focus = LogonControlId::handle;
          a()->sess().user_num(0);
          a()->reset_effective_sl();
          draw_full_card();
        } else {
          const auto nu_res = RunSixelNewUserCard(theme);
          if (nu_res == SixelLogonResult::logged_in || nu_res == SixelLogonResult::hangup) {
            return nu_res;
          }
          status_msg.clear();
          focus = LogonControlId::handle;
          draw_full_card();
        }
      } else {
        focus = *hit;
        refresh_controls();
      }
      continue;
    }

    if (key == TAB || key == COMMAND_DOWN) {
      cycle_focus(1);
      refresh_controls();
      continue;
    }
    if (key == COMMAND_UP) {
      cycle_focus(-1);
      refresh_controls();
      continue;
    }

    if (key == EXECUTE) {
      if (focus == LogonControlId::handle) {
        if (ToStringUpperCase(StringTrim(handle)) == "NEW") {
          if (const auto res = try_submit(); res) {
            return *res;
          }
        } else {
          focus = LogonControlId::password;
          refresh_controls();
        }
      } else if (focus == LogonControlId::password || focus == LogonControlId::sysop_password ||
                 focus == LogonControlId::btn_logon) {
        if (const auto res = try_submit(); res) {
          return *res;
        }
      } else if (focus == LogonControlId::btn_newuser) {
        if (show_sysop_pw) {
          // Backing out of the SY: challenge: drop the sysop's user record
          // and the lowered effective SL, as if no logon were in progress.
          show_sysop_pw = false;
          sysop_pw.clear();
          password.clear();
          handle.clear();
          status_msg.clear();
          focus = LogonControlId::handle;
          a()->sess().user_num(0);
          a()->reset_effective_sl();
          draw_full_card();
        } else {
          const auto nu_res = RunSixelNewUserCard(theme);
          if (nu_res == SixelLogonResult::logged_in || nu_res == SixelLogonResult::hangup) {
            return nu_res;
          }
          status_msg.clear();
          focus = LogonControlId::handle;
          draw_full_card();
        }
      }
      continue;
    }

    // Text editing for focused field.
    std::string* target = nullptr;
    int max_len = 30;
    bool upper = false;
    if (focus == LogonControlId::handle) {
      target = &handle;
      max_len = 30;
      upper = true;
    } else if (focus == LogonControlId::password) {
      target = &password;
      max_len = CurrentPasswordMaxLen();
    } else if (focus == LogonControlId::sysop_password && show_sysop_pw) {
      target = &sysop_pw;
      max_len = 20;
    }

    if (target != nullptr) {
      if (key == BACKSPACE || key == COMMAND_DELETE) {
        if (!target->empty()) {
          target->pop_back();
          status_msg.clear();
          refresh_controls();
        }
      } else if (key >= 32 && key <= 126) {
        if (static_cast<int>(target->size()) < max_len) {
          char ch = static_cast<char>(key);
          if (upper) {
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
          }
          target->push_back(ch);
          status_msg.clear();
          refresh_controls();
        }
      }
    }
  }
  return SixelLogonResult::hangup;
}

} // namespace wwiv::bbs
