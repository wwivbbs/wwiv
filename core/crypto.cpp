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
#include "core/crypto.h"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include "core/wwiv_windows.h"
// wwiv_windows.h must come first.
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/random.h>
#endif
#endif

namespace wwiv::core::crypto {

namespace {

constexpr std::array<uint32_t, 64> K = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

constexpr uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

// HMAC-SHA256 with the key already absorbed into the inner and outer hashes,
// so that PBKDF2 does not hash the padded key again on every iteration.
class HmacSha256 final {
public:
  explicit HmacSha256(std::string_view key) {
    std::array<uint8_t, SHA256_BLOCK_SIZE> k{};
    if (key.size() > SHA256_BLOCK_SIZE) {
      const auto d = sha256(key);
      std::copy(d.begin(), d.end(), k.begin());
    } else {
      std::memcpy(k.data(), key.data(), key.size());
    }
    std::array<uint8_t, SHA256_BLOCK_SIZE> pad{};
    for (std::size_t i = 0; i < SHA256_BLOCK_SIZE; i++) {
      pad[i] = static_cast<uint8_t>(k[i] ^ 0x36);
    }
    inner_.update(pad.data(), pad.size());
    for (std::size_t i = 0; i < SHA256_BLOCK_SIZE; i++) {
      pad[i] = static_cast<uint8_t>(k[i] ^ 0x5c);
    }
    outer_.update(pad.data(), pad.size());
    std::fill(k.begin(), k.end(), uint8_t{0});
    std::fill(pad.begin(), pad.end(), uint8_t{0});
  }

  [[nodiscard]] sha256_digest_t mac(const void* data, std::size_t len) const {
    auto inner = inner_;
    inner.update(data, len);
    const auto inner_digest = inner.finish();
    auto outer = outer_;
    outer.update(inner_digest.data(), inner_digest.size());
    return outer.finish();
  }

private:
  Sha256 inner_;
  Sha256 outer_;
};

} // namespace

Sha256::Sha256()
    : state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
             0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19} {}

void Sha256::transform(const uint8_t* block) {
  std::array<uint32_t, 64> w{};
  for (std::size_t i = 0; i < 16; i++) {
    w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
           (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
           (static_cast<uint32_t>(block[i * 4 + 2]) << 8) | static_cast<uint32_t>(block[i * 4 + 3]);
  }
  for (std::size_t i = 16; i < 64; i++) {
    const auto s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const auto s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  auto a = state_[0];
  auto b = state_[1];
  auto c = state_[2];
  auto d = state_[3];
  auto e = state_[4];
  auto f = state_[5];
  auto g = state_[6];
  auto h = state_[7];
  for (std::size_t i = 0; i < 64; i++) {
    const auto s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
    const auto ch = (e & f) ^ (~e & g);
    const auto t1 = h + s1 + ch + K[i] + w[i];
    const auto s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
    const auto maj = (a & b) ^ (a & c) ^ (b & c);
    const auto t2 = s0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  state_[0] += a;
  state_[1] += b;
  state_[2] += c;
  state_[3] += d;
  state_[4] += e;
  state_[5] += f;
  state_[6] += g;
  state_[7] += h;
}

void Sha256::update(const void* data, std::size_t len) {
  const auto* p = static_cast<const uint8_t*>(data);
  total_len_ += len;
  while (len > 0) {
    if (buffer_len_ == 0 && len >= SHA256_BLOCK_SIZE) {
      transform(p);
      p += SHA256_BLOCK_SIZE;
      len -= SHA256_BLOCK_SIZE;
      continue;
    }
    const auto n = std::min(len, SHA256_BLOCK_SIZE - buffer_len_);
    std::memcpy(buffer_.data() + buffer_len_, p, n);
    buffer_len_ += n;
    p += n;
    len -= n;
    if (buffer_len_ == SHA256_BLOCK_SIZE) {
      transform(buffer_.data());
      buffer_len_ = 0;
    }
  }
}

sha256_digest_t Sha256::finish() {
  const auto bit_len = total_len_ * 8;
  const uint8_t pad80 = 0x80;
  update(&pad80, 1);
  const uint8_t zero = 0;
  while (buffer_len_ != SHA256_BLOCK_SIZE - 8) {
    update(&zero, 1);
  }
  std::array<uint8_t, 8> len_be{};
  for (std::size_t i = 0; i < 8; i++) {
    len_be[i] = static_cast<uint8_t>(bit_len >> (56 - i * 8));
  }
  update(len_be.data(), len_be.size());

  sha256_digest_t out{};
  for (std::size_t i = 0; i < 8; i++) {
    out[i * 4] = static_cast<uint8_t>(state_[i] >> 24);
    out[i * 4 + 1] = static_cast<uint8_t>(state_[i] >> 16);
    out[i * 4 + 2] = static_cast<uint8_t>(state_[i] >> 8);
    out[i * 4 + 3] = static_cast<uint8_t>(state_[i]);
  }
  return out;
}

sha256_digest_t sha256(std::string_view data) {
  Sha256 s;
  s.update(data);
  return s.finish();
}

sha256_digest_t hmac_sha256(std::string_view key, std::string_view message) {
  const HmacSha256 h(key);
  return h.mac(message.data(), message.size());
}

std::vector<uint8_t> pbkdf2_hmac_sha256(std::string_view password, std::string_view salt,
                                        uint32_t iterations, std::size_t key_length) {
  if (iterations == 0 || key_length == 0) {
    return {};
  }
  const HmacSha256 prf(password);
  std::vector<uint8_t> out;
  out.reserve(key_length);
  std::vector<uint8_t> salt_block(salt.begin(), salt.end());
  salt_block.resize(salt.size() + 4);
  for (uint32_t block = 1; out.size() < key_length; block++) {
    // U1 = PRF(P, S || INT(i))
    salt_block[salt.size()] = static_cast<uint8_t>(block >> 24);
    salt_block[salt.size() + 1] = static_cast<uint8_t>(block >> 16);
    salt_block[salt.size() + 2] = static_cast<uint8_t>(block >> 8);
    salt_block[salt.size() + 3] = static_cast<uint8_t>(block);
    auto u = prf.mac(salt_block.data(), salt_block.size());
    auto t = u;
    for (uint32_t i = 1; i < iterations; i++) {
      u = prf.mac(u.data(), u.size());
      for (std::size_t j = 0; j < t.size(); j++) {
        t[j] ^= u[j];
      }
    }
    const auto n = std::min(t.size(), key_length - out.size());
    out.insert(out.end(), t.begin(), t.begin() + static_cast<std::ptrdiff_t>(n));
  }
  return out;
}

bool constant_time_equals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  unsigned diff = 0;
  for (std::size_t i = 0; i < a.size(); i++) {
    diff |= static_cast<unsigned>(static_cast<uint8_t>(a[i]) ^ static_cast<uint8_t>(b[i]));
  }
  return diff == 0;
}

bool constant_time_equals(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  return constant_time_equals(std::string_view(reinterpret_cast<const char*>(a.data()), a.size()),
                              std::string_view(reinterpret_cast<const char*>(b.data()), b.size()));
}

#ifdef _WIN32

bool secure_random_bytes(void* buffer, std::size_t len) {
  auto* p = static_cast<PUCHAR>(buffer);
  while (len > 0) {
    // BCryptGenRandom takes a ULONG, so ask for large buffers in chunks.
    const auto n = static_cast<ULONG>(std::min<std::size_t>(len, 0x10000));
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, p, n, BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
      return false;
    }
    p += n;
    len -= n;
  }
  return true;
}

#else

static bool read_dev_urandom(uint8_t* p, std::size_t len) {
  const auto fd = open("/dev/urandom", O_RDONLY);
  if (fd < 0) {
    return false;
  }
  while (len > 0) {
    const auto n = read(fd, p, len);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      close(fd);
      return false;
    }
    p += n;
    len -= static_cast<std::size_t>(n);
  }
  close(fd);
  return true;
}

bool secure_random_bytes(void* buffer, std::size_t len) {
  auto* p = static_cast<uint8_t*>(buffer);
#if defined(__linux__)
  while (len > 0) {
    const auto n = getrandom(p, len, 0);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      if (errno == ENOSYS) {
        // Kernel older than 3.17.
        return read_dev_urandom(p, len);
      }
      return false;
    }
    p += n;
    len -= static_cast<std::size_t>(n);
  }
  return true;
#else
  // TODO(OS/2): this is the only random source on non-Linux POSIX, and on OS/2
  // too. If /dev/urandom is missing there, every password hash fails (no salt),
  // so add a native OS/2 source or a fallback before shipping the OS/2 port.
  return read_dev_urandom(p, len);
#endif
}

#endif

std::optional<std::vector<uint8_t>> secure_random_bytes(std::size_t len) {
  std::vector<uint8_t> v(len);
  if (!secure_random_bytes(v.data(), v.size())) {
    return std::nullopt;
  }
  return v;
}

std::string to_hex(const uint8_t* data, std::size_t len) {
  static constexpr char digits[] = "0123456789abcdef";
  std::string s;
  s.reserve(len * 2);
  for (std::size_t i = 0; i < len; i++) {
    s.push_back(digits[data[i] >> 4]);
    s.push_back(digits[data[i] & 0x0f]);
  }
  return s;
}

std::string to_hex(const std::vector<uint8_t>& data) { return to_hex(data.data(), data.size()); }

std::string to_hex(const sha256_digest_t& data) { return to_hex(data.data(), data.size()); }

static int hex_value(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

std::optional<std::vector<uint8_t>> from_hex(std::string_view s) {
  if (s.size() % 2 != 0) {
    return std::nullopt;
  }
  std::vector<uint8_t> out;
  out.reserve(s.size() / 2);
  for (std::size_t i = 0; i < s.size(); i += 2) {
    const auto hi = hex_value(s[i]);
    const auto lo = hex_value(s[i + 1]);
    if (hi < 0 || lo < 0) {
      return std::nullopt;
    }
    out.push_back(static_cast<uint8_t>((hi << 4) | lo));
  }
  return out;
}

} // namespace wwiv::core::crypto
