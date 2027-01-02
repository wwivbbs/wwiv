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
#ifndef INCLUDED_CORE_CRYPTO_H
#define INCLUDED_CORE_CRYPTO_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * Small, self contained crypto helpers used for storing user passwords.
 *
 * - SHA-256 (FIPS 180-4)
 * - HMAC-SHA256 (RFC 2104)
 * - PBKDF2-HMAC-SHA256 (RFC 8018, formerly RFC 2898)
 * - Bytes from the operating system's random number generator.
 *
 * These do not depend on cryptlib or OpenSSL so that they are available on
 * every platform and build of WWIV.
 */
namespace wwiv::core::crypto {

/** Size of a SHA-256 digest in bytes. */
inline constexpr std::size_t SHA256_DIGEST_SIZE = 32;
/** Size of a SHA-256 message block in bytes. */
inline constexpr std::size_t SHA256_BLOCK_SIZE = 64;

using sha256_digest_t = std::array<uint8_t, SHA256_DIGEST_SIZE>;

/** Incremental SHA-256. Call update as often as needed, then finish once. */
class Sha256 final {
public:
  Sha256();
  void update(const void* data, std::size_t len);
  void update(std::string_view s) { update(s.data(), s.size()); }
  /** Returns the digest. The object must not be updated after this. */
  [[nodiscard]] sha256_digest_t finish();

private:
  void transform(const uint8_t* block);

  std::array<uint32_t, 8> state_{};
  std::array<uint8_t, SHA256_BLOCK_SIZE> buffer_{};
  std::size_t buffer_len_{0};
  uint64_t total_len_{0};
};

/** Returns the SHA-256 digest of data. */
[[nodiscard]] sha256_digest_t sha256(std::string_view data);

/** Returns HMAC-SHA256(key, message). */
[[nodiscard]] sha256_digest_t hmac_sha256(std::string_view key, std::string_view message);

/**
 * Derives key_length bytes from password and salt using PBKDF2 with
 * HMAC-SHA256 and the given iteration count. Returns an empty vector if
 * iterations or key_length is 0.
 */
[[nodiscard]] std::vector<uint8_t> pbkdf2_hmac_sha256(std::string_view password,
                                                      std::string_view salt, uint32_t iterations,
                                                      std::size_t key_length);

/**
 * Compares two byte strings in time that depends only on their lengths, not
 * on where they first differ.
 */
[[nodiscard]] bool constant_time_equals(std::string_view a, std::string_view b);
[[nodiscard]] bool constant_time_equals(const std::vector<uint8_t>& a,
                                        const std::vector<uint8_t>& b);

/**
 * Fills buffer with len bytes from the operating system's cryptographically
 * secure random number generator (getrandom or /dev/urandom on POSIX and
 * BCryptGenRandom on Windows). Returns false if they could not be read, in
 * which case the buffer must not be used.
 */
[[nodiscard]] bool secure_random_bytes(void* buffer, std::size_t len);

/** Returns len secure random bytes, or std::nullopt if they could not be read. */
[[nodiscard]] std::optional<std::vector<uint8_t>> secure_random_bytes(std::size_t len);

/** Returns the bytes as lower case hex. */
[[nodiscard]] std::string to_hex(const uint8_t* data, std::size_t len);
[[nodiscard]] std::string to_hex(const std::vector<uint8_t>& data);
[[nodiscard]] std::string to_hex(const sha256_digest_t& data);

/** Parses hex (either case). Returns std::nullopt if s is not valid hex. */
[[nodiscard]] std::optional<std::vector<uint8_t>> from_hex(std::string_view s);

} // namespace wwiv::core::crypto

#endif
