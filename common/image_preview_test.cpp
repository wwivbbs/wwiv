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

#include "common/terminal_caps.h"
#include "core/file.h"
#include "core/test/file_helper.h"
#include "gtest/gtest.h"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::core::test;

namespace {

void WriteFile(const std::filesystem::path& path, const std::string& data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

void PutLE16(std::string& s, uint16_t v) {
  s += static_cast<char>(v & 0xff);
  s += static_cast<char>((v >> 8) & 0xff);
}

void PutLE32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    s += static_cast<char>((v >> (8 * i)) & 0xff);
  }
}

// A 24-bit uncompressed BMP, rows bottom up, BGR.
std::string MakeBmp(int width, int height, const std::vector<uint8_t>& rgb) {
  const int stride = (width * 3 + 3) & ~3;
  std::string s = "BM";
  PutLE32(s, static_cast<uint32_t>(54 + stride * height));
  PutLE32(s, 0);
  PutLE32(s, 54);
  PutLE32(s, 40);
  PutLE32(s, static_cast<uint32_t>(width));
  PutLE32(s, static_cast<uint32_t>(height));
  PutLE16(s, 1);
  PutLE16(s, 24);
  PutLE32(s, 0);
  PutLE32(s, static_cast<uint32_t>(stride * height));
  PutLE32(s, 2835);
  PutLE32(s, 2835);
  PutLE32(s, 0);
  PutLE32(s, 0);
  for (int y = height - 1; y >= 0; --y) {
    for (int x = 0; x < width; ++x) {
      const auto i = (static_cast<size_t>(y) * width + x) * 3;
      s += static_cast<char>(rgb[i + 2]);
      s += static_cast<char>(rgb[i + 1]);
      s += static_cast<char>(rgb[i]);
    }
    s.append(static_cast<size_t>(stride - width * 3), '\0');
  }
  return s;
}

rgb_image_t SolidImage(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
  rgb_image_t img;
  img.width = w;
  img.height = h;
  for (int i = 0; i < w * h; ++i) {
    img.rgb.push_back(r);
    img.rgb.push_back(g);
    img.rgb.push_back(b);
  }
  return img;
}

class ImagePreviewTest : public ::testing::Test {
public:
  ImagePreviewTest() : dir_(files_.TempDir()) {}

  std::filesystem::path Write(const std::string& name, const std::string& data) {
    const auto p = dir_ / name;
    WriteFile(p, data);
    return p;
  }

protected:
  FileHelper files_;
  std::filesystem::path dir_;
};

} // namespace

TEST(ImagePreviewTypeTest, Extensions) {
  EXPECT_EQ(PreviewImageType("pic.six"), preview_image_type_t::sixel);
  EXPECT_EQ(PreviewImageType("PIC.SIX"), preview_image_type_t::sixel);
  for (const auto* n : {"a.jpg", "a.JPG", "a.jpeg", "a.JPEG", "a.JpG", "a.png", "a.PNG",
                        "a.gif", "a.Gif", "a.bmp", "a.BMP", "a.webp", "a.WEBP",
                        "/dloads/nasa/EPOD.Jpg"}) {
    EXPECT_EQ(PreviewImageType(n), preview_image_type_t::raster) << n;
  }
  for (const auto* n : {"a.zip", "a.txt", "a.ans", "a", "a.jpg.zip", "jpg", "a.sixx", ""}) {
    EXPECT_EQ(PreviewImageType(n), preview_image_type_t::none) << n;
  }
}

TEST(ImagePreviewSizeTest, FitImageSize) {
  // Already fits: unchanged.
  auto s = FitImageSize(100, 50, 800, 400);
  EXPECT_EQ(s.width, 100);
  EXPECT_EQ(s.height, 50);
  // Too wide: scaled by width.
  s = FitImageSize(1600, 400, 800, 400);
  EXPECT_EQ(s.width, 800);
  EXPECT_EQ(s.height, 200);
  // Too tall: scaled by height.
  s = FitImageSize(400, 1600, 800, 400);
  EXPECT_EQ(s.width, 100);
  EXPECT_EQ(s.height, 400);
  // Extreme proportions keep at least one pixel.
  s = FitImageSize(10000, 1, 100, 100);
  EXPECT_EQ(s.width, 100);
  EXPECT_EQ(s.height, 1);
  s = FitImageSize(0, 5, 100, 100);
  EXPECT_EQ(s.width, 0);
}

TEST_F(ImagePreviewTest, DecodeBmp) {
  // 2x2: red, green / blue, white.
  const std::vector<uint8_t> rgb{255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255};
  const auto p = Write("test.bmp", MakeBmp(2, 2, rgb));
  const auto img = DecodeImageFile(p);
  ASSERT_TRUE(img.has_value());
  EXPECT_EQ(img->width, 2);
  EXPECT_EQ(img->height, 2);
  EXPECT_EQ(img->rgb, rgb);
}

TEST_F(ImagePreviewTest, DecodeRejectsBadFiles) {
  EXPECT_FALSE(DecodeImageFile(dir_ / "missing.png").has_value());
  EXPECT_FALSE(DecodeImageFile(Write("text.png", "this is not an image")).has_value());
  EXPECT_FALSE(DecodeImageFile(Write("nodata.bmp", "BM")).has_value());
  EXPECT_FALSE(DecodeImageFile(Write("junk.gif", std::string("GIF89a") + std::string(20, '\x01'))).has_value());
  EXPECT_FALSE(DecodeImageFile(Write("empty.jpg", "")).has_value());
  EXPECT_FALSE(DecodeImageFile(Write("bad.webp", "RIFF\0\0\0\0WEBPVP8 garbage")).has_value());
  EXPECT_FALSE(DecodeImageFile(dir_).has_value()); // a directory
}

TEST_F(ImagePreviewTest, EncodeSolidColor) {
  const auto sixel = EncodeImageAsSixel(SolidImage(4, 3, 255, 0, 0), 800, 400);
  ASSERT_FALSE(sixel.empty());
  const auto found = FindSixelData(sixel);
  EXPECT_EQ(found, sixel);
  const auto size = SixelRasterSize(sixel);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(size->width, 4);
  EXPECT_EQ(size->height, 3);
  // One color, red, defined as 100;0;0 percent.
  EXPECT_NE(sixel.find("#0;2;100;0;0"), std::string::npos) << sixel;
  EXPECT_EQ(sixel.find("#1;2;"), std::string::npos) << sixel;
  // 3 rows: all three bits of each sixel, so '?' + 7 = 'F', four times.
  EXPECT_NE(sixel.find("#0!4F"), std::string::npos) << sixel;
}

TEST_F(ImagePreviewTest, EncodeScalesDownToFit) {
  const auto sixel = EncodeImageAsSixel(SolidImage(1600, 800, 0, 0, 255), 800, 460);
  const auto size = SixelRasterSize(sixel);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(size->width, 800);
  EXPECT_EQ(size->height, 400);
}

TEST_F(ImagePreviewTest, EncodeMultipleBandsAndColors) {
  // 5x14, left half green and right half white, so several 6-row bands.
  rgb_image_t img;
  img.width = 5;
  img.height = 14;
  for (int y = 0; y < 14; ++y) {
    for (int x = 0; x < 5; ++x) {
      if (x < 2) {
        img.rgb.insert(img.rgb.end(), {0, 255, 0});
      } else {
        img.rgb.insert(img.rgb.end(), {255, 255, 255});
      }
    }
  }
  const auto sixel = EncodeImageAsSixel(img, 800, 400);
  ASSERT_EQ(FindSixelData(sixel), sixel);
  const auto size = SixelRasterSize(sixel);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(size->width, 5);
  EXPECT_EQ(size->height, 14);
  EXPECT_NE(sixel.find("#0;2;"), std::string::npos);
  EXPECT_NE(sixel.find("#1;2;"), std::string::npos);
  EXPECT_EQ(sixel.find("#2;2;"), std::string::npos);
  // 14 rows is 3 bands, so two band separators.
  EXPECT_EQ(std::count(sixel.begin(), sixel.end(), '-'), 2) << sixel;
}

TEST_F(ImagePreviewTest, EncodeManyColorsUsesAtMost256) {
  rgb_image_t img;
  img.width = 64;
  img.height = 64;
  for (int y = 0; y < 64; ++y) {
    for (int x = 0; x < 64; ++x) {
      img.rgb.push_back(static_cast<uint8_t>(x * 4));
      img.rgb.push_back(static_cast<uint8_t>(y * 4));
      img.rgb.push_back(static_cast<uint8_t>((x * y) % 256));
    }
  }
  const auto sixel = EncodeImageAsSixel(img, 800, 400);
  ASSERT_EQ(FindSixelData(sixel), sixel);
  int colors = 0;
  for (size_t i = sixel.find(";2;"); i != std::string::npos; i = sixel.find(";2;", i + 1)) {
    ++colors;
  }
  EXPECT_GT(colors, 1);
  EXPECT_LE(colors, 256);
}

TEST(ImagePreviewEncodeTest, EncodeRejectsBadImages) {
  EXPECT_TRUE(EncodeImageAsSixel({}, 100, 100).empty());
  rgb_image_t bad;
  bad.width = 4;
  bad.height = 4;
  bad.rgb.resize(5);
  EXPECT_TRUE(EncodeImageAsSixel(bad, 100, 100).empty());
}

namespace {

std::string FromBase64(const std::string& in) {
  static const std::string chars =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  int val = 0;
  int bits = -8;
  for (const auto c : in) {
    const auto pos = chars.find(c);
    if (pos == std::string::npos) {
      continue;
    }
    val = (val << 6) + static_cast<int>(pos);
    bits += 6;
    if (bits >= 0) {
      out += static_cast<char>((val >> bits) & 0xff);
      bits -= 8;
    }
  }
  return out;
}

// 4x3 solid color images.
const char* kJpeg4x3 =
    "/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAgGBgcGBQgHBwcJCQgKDBQNDAsLDBkSEw8UHRofHh0aHBwgJC4nICIsIxwcKDcpLDAx"
    "NDQ0Hyc5PTgyPC4zNDL/2wBDAQkJCQwLDBgNDRgyIRwhMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIyMjIy"
    "MjIyMjIyMjL/wAARCAADAAQDASIAAhEBAxEB/8QAHwAAAQUBAQEBAQEAAAAAAAAAAAECAwQFBgcICQoL/8QAtRAAAgEDAwIEAwUF"
    "BAQAAAF9AQIDAAQRBRIhMUEGE1FhByJxFDKBkaEII0KxwRVS0fAkM2JyggkKFhcYGRolJicoKSo0NTY3ODk6Q0RFRkdISUpTVFVW"
    "V1hZWmNkZWZnaGlqc3R1dnd4eXqDhIWGh4iJipKTlJWWl5iZmqKjpKWmp6ipqrKztLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uHi"
    "4+Tl5ufo6erx8vP09fb3+Pn6/8QAHwEAAwEBAQEBAQEBAQAAAAAAAAECAwQFBgcICQoL/8QAtREAAgECBAQDBAcFBAQAAQJ3AAEC"
    "AxEEBSExBhJBUQdhcRMiMoEIFEKRobHBCSMzUvAVYnLRChYkNOEl8RcYGRomJygpKjU2Nzg5OkNERUZHSElKU1RVVldYWVpjZGVm"
    "Z2hpanN0dXZ3eHl6goOEhYaHiImKkpOUlZaXmJmaoqOkpaanqKmqsrO0tba3uLm6wsPExcbHyMnK0tPU1dbX2Nna4uPk5ebn6Onq"
    "8vP09fb3+Pn6/9oADAMBAAIRAxEAPwDkKKKK8U/TD//Z";
const char* kPng4x3 =
    "iVBORw0KGgoAAAANSUhEUgAAAAQAAAADCAIAAAA7ljmRAAAAFElEQVR4nGM8ISfHAANMDEgAhQMAJtoBCkAAOw8AAAAASUVORK5CYII=";
const char* kGif4x3 = "R0lGODdhBAADAIEAAMgeHgAAAAAAAAAAACwAAAAABAADAAAICAABCBxIUGBAADs=";
const char* kWebp4x3 = "UklGRjoAAABXRUJQVlA4IC4AAACwAQCdASoEAAMAAUAmJaACdLoABDAAAP7x3I/4DdfFtMv/vYL/3YL/3YL/WwAA";
// The 4x3 PNG with its IHDR changed to 10000x10000 (CRC fixed).
const char* kPngBomb =
    "iVBORw0KGgoAAAANSUhEUgAAJxAAACcQCAIAAAA1LPVwAAAAFElEQVR4nGM8ISfHAANMDEgAhQMAJtoBCkAAOw8AAAAASUVORK5CYII=";
// The 4x3 PNG with its IHDR changed to 9000x4 (CRC fixed).
const char* kPngWide =
    "iVBORw0KGgoAAAANSUhEUgAAIygAAAAECAIAAABsjAOhAAAAFElEQVR4nGM8ISfHAANMDEgAhQMAJtoBCkAAOw8AAAAASUVORK5CYII=";

} // namespace

TEST_F(ImagePreviewTest, DecodeRealFormats) {
  for (const auto& [name, b64] : std::vector<std::pair<std::string, const char*>>{
           {"a.jpg", kJpeg4x3}, {"a.png", kPng4x3}, {"a.gif", kGif4x3}, {"a.webp", kWebp4x3}}) {
    const auto img = DecodeImageFile(Write(name, FromBase64(b64)));
    ASSERT_TRUE(img.has_value()) << name;
    EXPECT_EQ(img->width, 4) << name;
    EXPECT_EQ(img->height, 3) << name;
  }
}

TEST_F(ImagePreviewTest, DecodeRejectsTruncatedAndCorrupt) {
  for (const auto& [name, b64] : std::vector<std::pair<std::string, const char*>>{
           {"t.jpg", kJpeg4x3}, {"t.png", kPng4x3}, {"t.gif", kGif4x3}, {"t.webp", kWebp4x3}}) {
    auto data = FromBase64(b64);
    // Keep only the first part of the file.
    data.resize(name == "t.jpg" ? 20 : 16);
    EXPECT_FALSE(DecodeImageFile(Write(name, data)).has_value()) << name;
  }
  auto png = FromBase64(kPng4x3);
  png.replace(45, 10, std::string(10, '\x55')); // corrupt the image data
  const auto img = DecodeImageFile(Write("corrupt.png", png));
  // Either rejected, or decoded without crashing.
  if (img) {
    EXPECT_EQ(img->rgb.size(), static_cast<size_t>(img->width) * img->height * 3);
  }
  EXPECT_FALSE(DecodeImageFile(Write("corrupt.webp", "RIFF\x10\0\0\0WEBPVP8 \x04\0\0\0\xff\xff\xff\xff")).has_value());
}

TEST_F(ImagePreviewTest, DecodeRejectsPixelBombsFromHeader) {
  // 10000x10000 is over both the dimension and pixel limits.
  EXPECT_FALSE(DecodeImageFile(Write("bomb.png", FromBase64(kPngBomb))).has_value());
  // 9000x4 is over the dimension limit.
  EXPECT_FALSE(DecodeImageFile(Write("wide.png", FromBase64(kPngWide))).has_value());
  // A BMP header claiming 20000x20000 with no pixel data.
  std::string bmp = MakeBmp(2, 2, std::vector<uint8_t>(12, 7));
  bmp[18] = static_cast<char>(0x20);
  bmp[19] = static_cast<char>(0x4e); // width 20000
  bmp[22] = static_cast<char>(0x20);
  bmp[23] = static_cast<char>(0x4e); // height 20000
  EXPECT_FALSE(DecodeImageFile(Write("bomb.bmp", bmp)).has_value());
}

TEST_F(ImagePreviewTest, DecodeRejectsOversizedFile) {
  std::string big = FromBase64(kPng4x3);
  big.resize(static_cast<size_t>(kMaxPreviewImageFileSize) + 1, '\0');
  EXPECT_FALSE(DecodeImageFile(Write("big.png", big)).has_value());
  EXPECT_FALSE(ReadAndValidateSixelFile(Write("big.six", big)).has_value());
}

TEST(ImagePreviewSixelTest, ValidateSixelStream) {
  const std::string good = "\x1bP0;1;0q\"1;1;2;2#0;2;100;0;0#0@@\x1b\\";
  EXPECT_TRUE(ValidateSixelStream(good));
  EXPECT_TRUE(ValidateSixelStream("\x1bPq#0;2;0;0;0???" "?-#0????\x1b\\\r\n"));
  EXPECT_TRUE(ValidateSixelStream("\x1bP7;0q#0!4? $\x1b\\  "));
  EXPECT_TRUE(ValidateSixelStream(EncodeImageAsSixel(SolidImage(20, 20, 1, 2, 3), 800, 400)));

  EXPECT_FALSE(ValidateSixelStream(""));
  EXPECT_FALSE(ValidateSixelStream("not sixel"));
  // Missing ST.
  EXPECT_FALSE(ValidateSixelStream("\x1bPq#0;2;100;0;0#0@@"));
  // Not starting with the introducer.
  EXPECT_FALSE(ValidateSixelStream("x" + good));
  // Other DCS, not Sixel.
  EXPECT_FALSE(ValidateSixelStream("\x1bP0;1|0\x1b\\"));
  // Embedded OSC, CSI, and DCS.
  EXPECT_FALSE(ValidateSixelStream("\x1bPq#0@@\x1b]0;pwn\x07#0@@\x1b\\"));
  EXPECT_FALSE(ValidateSixelStream("\x1bPq#0@@\x1b[2J#0@@\x1b\\"));
  EXPECT_FALSE(ValidateSixelStream("\x1bPq#0@@\x1bP0q\x1b\\\x1b\\"));
  // BEL, other C0 controls, DEL, and C1 controls.
  EXPECT_FALSE(ValidateSixelStream(std::string("\x1bPq#0@@\x07\x1b\\", 12)));
  EXPECT_FALSE(ValidateSixelStream("\x1bPq#0@@\x01\x1b\\"));
  EXPECT_FALSE(ValidateSixelStream("\x1bPq#0@@\x7f\x1b\\"));
  EXPECT_FALSE(ValidateSixelStream("\x1bPq#0@@\x9b\x32J\x1b\\"));
  // Data after ST.
  EXPECT_FALSE(ValidateSixelStream(good + "\x1b[2J"));
  // Too large.
  std::string huge = "\x1bPq";
  huge.append(static_cast<size_t>(kMaxPreviewImageFileSize), '?');
  huge += "\x1b\\";
  EXPECT_FALSE(ValidateSixelStream(huge));
}

TEST_F(ImagePreviewTest, ReadAndValidateSixelFile) {
  const std::string good = "\x1bPq\"1;1;2;2#0;2;100;0;0#0@@\x1b\\";
  const auto data = ReadAndValidateSixelFile(Write("good.six", good));
  ASSERT_TRUE(data.has_value());
  EXPECT_EQ(data.value(), good);
  EXPECT_FALSE(ReadAndValidateSixelFile(Write("osc.six", "\x1bPq#0@@\x1b]0;pwn\x07\x1b\\")).has_value());
  EXPECT_FALSE(ReadAndValidateSixelFile(dir_ / "missing.six").has_value());
  EXPECT_FALSE(ReadAndValidateSixelFile(dir_).has_value());
}

TEST_F(ImagePreviewTest, EncodeClampsHugeTargetSize) {
  const auto img = SolidImage(3000, 2000, 10, 20, 30);
  const auto sixel = EncodeImageAsSixel(img, 1000000, 1000000);
  const auto size = SixelRasterSize(sixel);
  ASSERT_TRUE(size.has_value());
  EXPECT_LE(size->width, kMaxPreviewWidth);
  EXPECT_LE(size->height, kMaxPreviewHeight);
  EXPECT_EQ(size->width, 1620);
  EXPECT_EQ(size->height, 1080);
  // Zero or negative bounds still give a valid, tiny image.
  const auto tiny = EncodeImageAsSixel(img, 0, -5);
  const auto tsize = SixelRasterSize(tiny);
  ASSERT_TRUE(tsize.has_value());
  EXPECT_EQ(tsize->width, 1);
  EXPECT_EQ(tsize->height, 1);
}
