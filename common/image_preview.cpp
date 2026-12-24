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

#include "common/image_preview.h"

#include "core/file.h"
#include "core/log.h"
#include "core/strings.h"
#include "deps/stb/stb_image.h"
#include "deps/libwebp/src/webp/decode.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <memory>
#include <map>
#include <system_error>

namespace wwiv::common {

using namespace wwiv::core;
using namespace wwiv::strings;

preview_image_type_t PreviewImageType(const std::filesystem::path& path) {
  const auto ext = ToStringLowerCase(path.extension().string());
  if (ext == ".six") {
    return preview_image_type_t::sixel;
  }
  if (ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".gif" || ext == ".bmp" ||
      ext == ".webp") {
    return preview_image_type_t::raster;
  }
  return preview_image_type_t::none;
}

namespace {

bool IsWebP(const std::string& data) {
  return data.size() >= 12 && data.compare(0, 4, "RIFF") == 0 && data.compare(8, 4, "WEBP") == 0;
}

bool SizeAllowed(int64_t width, int64_t height) {
  return width > 0 && height > 0 && width <= kMaxPreviewImageDimension &&
         height <= kMaxPreviewImageDimension && width * height <= kMaxPreviewImagePixels;
}

// Reads the whole file, if it is a regular file no larger than the limit.
std::optional<std::string> ReadImageFile(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    return std::nullopt;
  }
  const auto size = std::filesystem::file_size(path, ec);
  if (ec || size == 0 || size > kMaxPreviewImageFileSize) {
    return std::nullopt;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  std::string data(static_cast<size_t>(size), '\0');
  in.read(data.data(), static_cast<std::streamsize>(size));
  if (in.gcount() != static_cast<std::streamsize>(size)) {
    return std::nullopt;
  }
  return data;
}

// Copies RGBA pixels, drawing transparent pixels over black.
rgb_image_t FromRGBA(const uint8_t* rgba, int width, int height) {
  rgb_image_t img;
  img.width = width;
  img.height = height;
  const auto pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
  img.rgb.resize(pixels * 3);
  for (size_t i = 0; i < pixels; ++i) {
    const int a = rgba[i * 4 + 3];
    for (int c = 0; c < 3; ++c) {
      img.rgb[i * 3 + c] = static_cast<uint8_t>((rgba[i * 4 + c] * a + 127) / 255);
    }
  }
  return img;
}

std::optional<rgb_image_t> DecodeWebP(const std::string& data) {
  const auto* bytes = reinterpret_cast<const uint8_t*>(data.data());
  int width = 0;
  int height = 0;
  if (!WebPGetInfo(bytes, data.size(), &width, &height) || !SizeAllowed(width, height)) {
    return std::nullopt;
  }
  // Freed even if FromRGBA() throws, for example std::bad_alloc.
  const std::unique_ptr<uint8_t, decltype(&WebPFree)> rgba(
      WebPDecodeRGBA(bytes, data.size(), &width, &height), &WebPFree);
  if (!rgba) {
    return std::nullopt;
  }
  return SizeAllowed(width, height) ? std::optional<rgb_image_t>(FromRGBA(rgba.get(), width, height))
                                    : std::nullopt;
}

std::optional<rgb_image_t> DecodeWithStb(const std::string& data) {
  if (data.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
    return std::nullopt;
  }
  const auto* bytes = reinterpret_cast<const stbi_uc*>(data.data());
  const auto len = static_cast<int>(data.size());
  int width = 0;
  int height = 0;
  int comp = 0;
  if (!stbi_info_from_memory(bytes, len, &width, &height, &comp) ||
      !SizeAllowed(width, height)) {
    return std::nullopt;
  }
  // Freed even if FromRGBA() throws, for example std::bad_alloc.
  const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> rgba(
      stbi_load_from_memory(bytes, len, &width, &height, &comp, 4), &stbi_image_free);
  if (!rgba) {
    return std::nullopt;
  }
  return SizeAllowed(width, height) ? std::optional<rgb_image_t>(FromRGBA(rgba.get(), width, height))
                                    : std::nullopt;
}

} // namespace

std::optional<rgb_image_t> DecodeImageFile(const std::filesystem::path& path) {
  const auto data = ReadImageFile(path);
  if (!data) {
    LOG(INFO) << "DecodeImageFile: Can't read image file: " << path.string();
    return std::nullopt;
  }
  auto img = IsWebP(data.value()) ? DecodeWebP(data.value()) : DecodeWithStb(data.value());
  if (!img) {
    LOG(INFO) << "DecodeImageFile: Can't decode image file: " << path.string();
  }
  return img;
}

image_size_t FitImageSize(int width, int height, int max_width, int max_height) {
  if (width <= 0 || height <= 0) {
    return {};
  }
  max_width = std::max(max_width, 1);
  max_height = std::max(max_height, 1);
  if (width <= max_width && height <= max_height) {
    return {width, height};
  }
  const double scale = std::min(static_cast<double>(max_width) / width,
                                static_cast<double>(max_height) / height);
  const auto w = std::max(1, static_cast<int>(std::lround(width * scale)));
  const auto h = std::max(1, static_cast<int>(std::lround(height * scale)));
  return {std::min(w, max_width), std::min(h, max_height)};
}

namespace {

// Averages the source pixels that fall in each output pixel.
rgb_image_t ScaleImage(const rgb_image_t& src, image_size_t size) {
  if (size.width == src.width && size.height == src.height) {
    return src;
  }
  rgb_image_t dst;
  dst.width = size.width;
  dst.height = size.height;
  dst.rgb.resize(static_cast<size_t>(size.width) * static_cast<size_t>(size.height) * 3);
  for (int y = 0; y < size.height; ++y) {
    const int sy0 = static_cast<int>(static_cast<int64_t>(y) * src.height / size.height);
    const int sy1 = std::max(
        sy0 + 1, static_cast<int>(static_cast<int64_t>(y + 1) * src.height / size.height));
    for (int x = 0; x < size.width; ++x) {
      const int sx0 = static_cast<int>(static_cast<int64_t>(x) * src.width / size.width);
      const int sx1 = std::max(
          sx0 + 1, static_cast<int>(static_cast<int64_t>(x + 1) * src.width / size.width));
      std::array<int64_t, 3> sum{};
      int64_t count = 0;
      for (int sy = sy0; sy < sy1 && sy < src.height; ++sy) {
        for (int sx = sx0; sx < sx1 && sx < src.width; ++sx) {
          const auto i = (static_cast<size_t>(sy) * src.width + sx) * 3;
          for (int c = 0; c < 3; ++c) {
            sum[c] += src.rgb[i + c];
          }
          ++count;
        }
      }
      const auto o = (static_cast<size_t>(y) * size.width + x) * 3;
      for (int c = 0; c < 3; ++c) {
        dst.rgb[o + c] = static_cast<uint8_t>(count > 0 ? (sum[c] + count / 2) / count : 0);
      }
    }
  }
  return dst;
}

struct Color {
  int r{0};
  int g{0};
  int b{0};
  bool operator<(const Color& o) const {
    if (r != o.r) {
      return r < o.r;
    }
    if (g != o.g) {
      return g < o.g;
    }
    return b < o.b;
  }
};

constexpr int kMaxPaletteColors = 256;

// Maps each pixel to a palette index. Uses the image's own colors if it has
// 256 or fewer; otherwise median cut picks up to 256 colors, and each pixel
// gets the closest one.
std::vector<uint8_t> Quantize(const rgb_image_t& img, std::vector<Color>& palette) {
  const auto pixels = static_cast<size_t>(img.width) * static_cast<size_t>(img.height);
  std::map<Color, int> counts;
  bool many = false;
  for (size_t i = 0; i < pixels; ++i) {
    const Color c{img.rgb[i * 3], img.rgb[i * 3 + 1], img.rgb[i * 3 + 2]};
    ++counts[c];
    if (static_cast<int>(counts.size()) > kMaxPaletteColors * 16) {
      // Too many colors to keep counting them all exactly; quantize coarsely.
      many = true;
      break;
    }
  }

  std::vector<uint8_t> indices(pixels);
  palette.clear();
  if (!many && static_cast<int>(counts.size()) <= kMaxPaletteColors) {
    std::map<Color, uint8_t> index_of;
    for (const auto& [c, n] : counts) {
      index_of[c] = static_cast<uint8_t>(palette.size());
      palette.push_back(c);
    }
    for (size_t i = 0; i < pixels; ++i) {
      indices[i] = index_of[Color{img.rgb[i * 3], img.rgb[i * 3 + 1], img.rgb[i * 3 + 2]}];
    }
    return indices;
  }

  // Median cut on colors rounded to 5 bits per channel.
  struct Entry {
    Color c;
    int count;
  };
  std::map<Color, int> coarse;
  for (size_t i = 0; i < pixels; ++i) {
    const Color c{img.rgb[i * 3] >> 3, img.rgb[i * 3 + 1] >> 3, img.rgb[i * 3 + 2] >> 3};
    ++coarse[c];
  }
  std::vector<Entry> entries;
  entries.reserve(coarse.size());
  for (const auto& [c, n] : coarse) {
    entries.push_back({c, n});
  }

  struct Box {
    size_t begin;
    size_t end;
  };
  std::vector<Box> boxes{{0, entries.size()}};
  while (static_cast<int>(boxes.size()) < kMaxPaletteColors) {
    // Split the box with the largest range along its longest axis.
    int best = -1;
    int best_range = 0;
    int best_axis = 0;
    for (size_t b = 0; b < boxes.size(); ++b) {
      if (boxes[b].end - boxes[b].begin < 2) {
        continue;
      }
      std::array<int, 3> lo{255, 255, 255};
      std::array<int, 3> hi{0, 0, 0};
      for (size_t i = boxes[b].begin; i < boxes[b].end; ++i) {
        const std::array<int, 3> v{entries[i].c.r, entries[i].c.g, entries[i].c.b};
        for (int c = 0; c < 3; ++c) {
          lo[c] = std::min(lo[c], v[c]);
          hi[c] = std::max(hi[c], v[c]);
        }
      }
      for (int c = 0; c < 3; ++c) {
        if (hi[c] - lo[c] > best_range) {
          best_range = hi[c] - lo[c];
          best = static_cast<int>(b);
          best_axis = c;
        }
      }
    }
    if (best < 0) {
      break;
    }
    auto& box = boxes[best];
    const auto axis = best_axis;
    std::sort(entries.begin() + static_cast<long>(box.begin),
              entries.begin() + static_cast<long>(box.end), [axis](const Entry& a, const Entry& b) {
                const std::array<int, 3> va{a.c.r, a.c.g, a.c.b};
                const std::array<int, 3> vb{b.c.r, b.c.g, b.c.b};
                return va[axis] < vb[axis];
              });
    // Split at the median by pixel count.
    int64_t total = 0;
    for (size_t i = box.begin; i < box.end; ++i) {
      total += entries[i].count;
    }
    int64_t acc = 0;
    size_t mid = box.begin;
    for (size_t i = box.begin; i + 1 < box.end; ++i) {
      acc += entries[i].count;
      mid = i + 1;
      if (acc * 2 >= total) {
        break;
      }
    }
    const Box right{mid, box.end};
    box.end = mid;
    boxes.push_back(right);
  }

  for (const auto& box : boxes) {
    std::array<int64_t, 3> sum{};
    int64_t count = 0;
    for (size_t i = box.begin; i < box.end; ++i) {
      sum[0] += static_cast<int64_t>(entries[i].c.r) * entries[i].count;
      sum[1] += static_cast<int64_t>(entries[i].c.g) * entries[i].count;
      sum[2] += static_cast<int64_t>(entries[i].c.b) * entries[i].count;
      count += entries[i].count;
    }
    // Back from 5 bits (0-31) to 8 bits (0-255).
    const auto to8 = [count](int64_t s) {
      const auto v5 = count > 0 ? (s + count / 2) / count : 0;
      return static_cast<int>(std::min<int64_t>(255, v5 * 255 / 31));
    };
    palette.push_back({to8(sum[0]), to8(sum[1]), to8(sum[2])});
  }

  // Nearest palette color for each 15-bit RGB value seen so far, or -1.
  // A fixed 32K entry table, so there are no per-color allocations.
  std::vector<int16_t> cache(32768, -1);
  const auto cache_index = [](const Color& c) {
    return static_cast<size_t>(((c.r >> 3) << 10) | ((c.g >> 3) << 5) | (c.b >> 3));
  };
  for (size_t i = 0; i < pixels; ++i) {
    const Color c{img.rgb[i * 3], img.rgb[i * 3 + 1], img.rgb[i * 3 + 2]};
    if (const auto cached = cache[cache_index(c)]; cached >= 0) {
      indices[i] = static_cast<uint8_t>(cached);
      continue;
    }
    int best = 0;
    int best_dist = std::numeric_limits<int>::max();
    for (size_t p = 0; p < palette.size(); ++p) {
      const int dr = c.r - palette[p].r;
      const int dg = c.g - palette[p].g;
      const int db = c.b - palette[p].b;
      const int dist = dr * dr + dg * dg + db * db;
      if (dist < best_dist) {
        best_dist = dist;
        best = static_cast<int>(p);
      }
    }
    cache[cache_index(c)] = static_cast<int16_t>(best);
    indices[i] = static_cast<uint8_t>(best);
  }
  return indices;
}

void AppendRun(std::string& out, char ch, int count) {
  if (count <= 0) {
    return;
  }
  if (count <= 3) {
    out.append(static_cast<size_t>(count), ch);
    return;
  }
  out += '!';
  out += std::to_string(count);
  out += ch;
}

} // namespace

std::string EncodeImageAsSixel(const rgb_image_t& image, int max_width, int max_height) {
  if (image.width <= 0 || image.height <= 0 ||
      image.rgb.size() !=
          static_cast<size_t>(image.width) * static_cast<size_t>(image.height) * 3) {
    return {};
  }
  max_width = std::clamp(max_width, 1, kMaxPreviewWidth);
  max_height = std::clamp(max_height, 1, kMaxPreviewHeight);
  const auto img = ScaleImage(image, FitImageSize(image.width, image.height, max_width, max_height));
  std::vector<Color> palette;
  const auto indices = Quantize(img, palette);

  // P2 = 1: pixels not drawn by any color are left as they are.
  std::string out = "\x1bP0;1;0q";
  out += StrCat("\"1;1;", img.width, ";", img.height);

  const auto pct = [](int v) { return (v * 100 + 127) / 255; };
  for (size_t p = 0; p < palette.size(); ++p) {
    out += StrCat("#", p, ";2;", pct(palette[p].r), ";", pct(palette[p].g), ";",
                  pct(palette[p].b));
  }

  const int width = img.width;
  // For each band of 6 rows, the sixel bits of each palette color at each
  // column: band_bits[p * width + x]. Filled in one pass over the band.
  std::vector<uint8_t> band_bits(palette.size() * static_cast<size_t>(width));
  std::vector<char> used(palette.size(), 0);
  for (int y0 = 0; y0 < img.height; y0 += 6) {
    std::fill(band_bits.begin(), band_bits.end(), static_cast<uint8_t>(0));
    std::fill(used.begin(), used.end(), 0);
    for (int row = 0; row < 6 && y0 + row < img.height; ++row) {
      for (int x = 0; x < width; ++x) {
        const auto p = indices[static_cast<size_t>(y0 + row) * width + x];
        band_bits[static_cast<size_t>(p) * width + x] |= static_cast<uint8_t>(1 << row);
        used[p] = 1;
      }
    }
    bool first_color = true;
    for (size_t p = 0; p < palette.size(); ++p) {
      if (!used[p]) {
        continue;
      }
      if (!first_color) {
        out += '$'; // back to the start of this band
      }
      first_color = false;
      out += StrCat("#", p);
      const auto band = [&](int x) { return band_bits[p * static_cast<size_t>(width) + x]; };
      // Trailing empty columns can be left out.
      int last = width;
      while (last > 0 && band(last - 1) == 0) {
        --last;
      }
      int x = 0;
      while (x < last) {
        int run = 1;
        while (x + run < last && band(x + run) == band(x)) {
          ++run;
        }
        AppendRun(out, static_cast<char>(0x3f + band(x)), run);
        x += run;
      }
    }
    if (y0 + 6 < img.height) {
      out += '-'; // next band
    }
  }
  out += "\x1b\\";
  return out;
}

bool ValidateSixelStream(std::string_view data) {
  if (data.empty() || data.size() > kMaxPreviewImageFileSize) {
    return false;
  }
  // Sixel DCS introducer: ESC P, optional digits and ';', then 'q'.
  if (data.size() < 4 || data[0] != '\x1b' || data[1] != 'P') {
    return false;
  }
  auto q = std::string_view::size_type{2};
  while (q < data.size() && ((data[q] >= '0' && data[q] <= '9') || data[q] == ';')) {
    ++q;
  }
  if (q >= data.size() || data[q] != 'q') {
    return false;
  }

  const auto is_trailing_space = [](char c) {
    return c == '\r' || c == '\n' || c == ' ' || c == '\t';
  };
  auto end = data.size();
  while (end > 0 && is_trailing_space(data[end - 1])) {
    --end;
  }
  // ST (ESC \) must end it, after the 'q'.
  if (end < q + 3 || data[end - 2] != '\x1b' || data[end - 1] != '\\') {
    return false;
  }

  for (auto i = q + 1; i < end - 2; ++i) {
    const auto c = static_cast<unsigned char>(data[i]);
    if (c == '\r' || c == '\n' || c == ' ' || c == '\t') {
      continue;
    }
    const bool sixel_data = c >= '?' && c <= '~';
    const bool sixel_control = c == '"' || c == '#' || c == '!' || c == '$' || c == '-' ||
                               c == ';' || (c >= '0' && c <= '9');
    if (!sixel_data && !sixel_control) {
      return false;
    }
  }
  return true;
}

std::optional<std::string> ReadAndValidateSixelFile(const std::filesystem::path& path) {
  auto data = ReadImageFile(path);
  if (!data || !ValidateSixelStream(data.value())) {
    LOG(INFO) << "ReadAndValidateSixelFile: Not a valid Sixel file: " << path.string();
    return std::nullopt;
  }
  return data;
}

} // namespace wwiv::common
