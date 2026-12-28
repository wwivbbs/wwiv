// Copyright 2026 WWIV Software Services
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef INCLUDED_COMMON_IMAGE_PREVIEW_H
#define INCLUDED_COMMON_IMAGE_PREVIEW_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wwiv::common {

/** What kind of image a file in a transfer area is, by its extension. */
enum class preview_image_type_t {
  // Not an image file that can be previewed.
  none,
  // A .six file, which already holds a Sixel image.
  sixel,
  // A .jpg, .jpeg, .png, .gif, .bmp, or .webp file, converted to Sixel when shown.
  raster,
};

/**
 * Returns the kind of image path names, from its extension (case-insensitive):
 * .six is sixel, .jpg, .jpeg, .png, .gif, .bmp, and .webp are raster, and
 * anything else is none.
 */
[[nodiscard]] preview_image_type_t PreviewImageType(const std::filesystem::path& path);

/** A decoded image as 8-bit RGB, 3 bytes per pixel, row by row from the top. */
struct rgb_image_t {
  int width{0};
  int height{0};
  std::vector<uint8_t> rgb;
};

/**
 * Largest image file, in bytes, that is read for a preview, and largest width,
 * height, or pixel count of an image that is decoded.
 */
inline constexpr std::uintmax_t kMaxPreviewImageFileSize = 32 * 1024 * 1024;
inline constexpr int kMaxPreviewImageDimension = 8192;
inline constexpr int64_t kMaxPreviewImagePixels = 16 * 1024 * 1024;

/**
 * Largest preview, in pixels, that EncodeImageAsSixel() makes, however large
 * the requested bounds are.
 */
inline constexpr int kMaxPreviewWidth = 1920;
inline constexpr int kMaxPreviewHeight = 1080;

/**
 * Reads and decodes the .jpg, .jpeg, .png, .gif, .bmp, or .webp file at path.
 * Transparent pixels are drawn over black. Animated GIF and WebP files give
 * their first frame. Returns nothing if the file can't be read, is larger
 * than kMaxPreviewImageFileSize, isn't a supported image, is corrupt, or is
 * larger than the dimension or pixel limits.
 */
[[nodiscard]] std::optional<rgb_image_t> DecodeImageFile(const std::filesystem::path& path);

/**
 * Returns the size an image of width x height is scaled to so that it fits in
 * max_width x max_height pixels, keeping its proportions. Images that already
 * fit keep their size; images are never scaled up.
 */
struct image_size_t {
  int width{0};
  int height{0};
};
[[nodiscard]] image_size_t FitImageSize(int width, int height, int max_width, int max_height);

/**
 * Scales image down to fit in max_width x max_height pixels (see
 * FitImageSize), averaging the pixels that map to each new pixel, and returns
 * it as a Sixel image: ESC P 0 ; 1 ; 0 q, raster attributes, up to 256
 * palette colors, then the pixels, ending with ESC \. Returns an empty
 * string if the image is empty or its size doesn't match its pixels.
 */
[[nodiscard]] std::string EncodeImageAsSixel(const rgb_image_t& image, int max_width,
                                             int max_height);

/**
 * Reads the .six file at path, if it is a regular file no larger than
 * kMaxPreviewImageFileSize, and returns its contents only if they are a valid
 * Sixel stream (see ValidateSixelStream). Returns nothing otherwise.
 */
[[nodiscard]] std::optional<std::string> ReadAndValidateSixelFile(const std::filesystem::path& path);

/**
 * True if data is a single valid Sixel stream and nothing else that could
 * send other commands to the caller's terminal:
 * - It starts with a Sixel DCS introducer: ESC P, optional digits and ';',
 *   then 'q'.
 * - After optional CR, LF, space, or tab, it ends with ST (ESC \). Only CR,
 *   LF, space, or tab may follow ST.
 * - Between 'q' and ST there are only Sixel characters: printable ASCII from
 *   '?' to '~' (the sixel data), and '"', '#', '!', '$', '-', ';', and '0' to
 *   '9' (raster attributes, colors, repeats, and separators), plus CR, LF, space, and tab.
 *   No ESC, C0/C1 controls, or bytes over 0x7E are allowed there, so OSC, CSI,
 *   other DCS sequences, and similar can't be embedded.
 * Empty data, or data larger than kMaxPreviewImageFileSize, is not valid.
 */
[[nodiscard]] bool ValidateSixelStream(std::string_view data);

} // namespace wwiv::common

#endif
