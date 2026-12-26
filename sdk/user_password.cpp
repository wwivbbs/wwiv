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
#include "sdk/user_password.h"

#include "core/crypto.h"
#include "core/inifile.h"
#include "core/log.h"
#include "core/strings.h"
#include <algorithm>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace wwiv::sdk {

using namespace wwiv::core;
using namespace wwiv::strings;

static_assert(sizeof(userrec::pw_salt) == 16, "userrec::pw_salt is 16 bytes");
static_assert(sizeof(userrec::pw_hash) == crypto::SHA256_DIGEST_SIZE,
              "userrec::pw_hash is one SHA-256 digest");

static constexpr std::size_t PASSWORD_SALT_SIZE = sizeof(userrec::pw_salt);
static constexpr std::size_t PASSWORD_HASH_SIZE = sizeof(userrec::pw_hash);

password_policy_t password_policy_from_ini(const IniFile& ini) {
  password_policy_t p{};
  p.max_length = std::clamp(ini.value<int>("PW_MAX_LENGTH", p.max_length),
                            PASSWORD_MAX_LENGTH_FLOOR, PASSWORD_MAX_LENGTH_CEILING);
  p.min_length = std::clamp(ini.value<int>("PW_MIN_LENGTH", p.min_length), 1, p.max_length);
  p.case_sensitive = ini.value<bool>("PW_CASE_SENSITIVE", p.case_sensitive);
  p.require_upper = ini.value<bool>("PW_REQUIRE_UPPER", p.require_upper);
  p.require_lower = ini.value<bool>("PW_REQUIRE_LOWER", p.require_lower);
  p.require_digit = ini.value<bool>("PW_REQUIRE_DIGIT", p.require_digit);
  p.require_symbol = ini.value<bool>("PW_REQUIRE_SYMBOL", p.require_symbol);
  p.prompt_upgrade = ini.value<bool>("PW_PROMPT_UPGRADE", p.prompt_upgrade);
  p.force_upgrade = ini.value<bool>("PW_FORCE_UPGRADE", p.force_upgrade);
  const auto iterations = ini.value<long>("PW_HASH_ITERATIONS", static_cast<long>(p.iterations));
  p.iterations = static_cast<uint32_t>(std::clamp<long>(
      iterations, PASSWORD_MIN_ITERATIONS, static_cast<long>(PASSWORD_MAX_ITERATIONS)));
  if (!p.case_sensitive) {
    // Passwords are upper cased, so a lower case letter can not be required.
    p.require_lower = false;
  }
  return p;
}

static bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }
static bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
static bool is_digit(char c) { return c >= '0' && c <= '9'; }
static bool is_symbol(char c) {
  const auto u = static_cast<unsigned char>(c);
  return u >= 32 && !is_upper(c) && !is_lower(c) && !is_digit(c);
}

std::vector<std::string> password_policy_errors(const password_policy_t& policy,
                                                const std::string& password) {
  std::vector<std::string> errors;
  const auto pw = policy.case_sensitive ? password : fold_password_case(password);
  const auto len = static_cast<int>(pw.size());
  if (len < policy.min_length) {
    errors.push_back(StrCat("Must be at least ", policy.min_length, " characters long."));
  }
  if (len > policy.max_length) {
    errors.push_back(StrCat("Must be no more than ", policy.max_length, " characters long."));
  }
  if (policy.require_upper && std::none_of(pw.begin(), pw.end(), is_upper)) {
    errors.emplace_back("Must contain an uppercase letter.");
  }
  if (policy.require_lower && std::none_of(pw.begin(), pw.end(), is_lower)) {
    errors.emplace_back("Must contain a lowercase letter.");
  }
  if (policy.require_digit && std::none_of(pw.begin(), pw.end(), is_digit)) {
    errors.emplace_back("Must contain a digit.");
  }
  if (policy.require_symbol && std::none_of(pw.begin(), pw.end(), is_symbol)) {
    errors.emplace_back("Must contain a symbol.");
  }
  return errors;
}

bool password_meets_policy(const password_policy_t& policy, const std::string& password) {
  return password_policy_errors(policy, password).empty();
}

std::string password_policy_description(const password_policy_t& policy) {
  auto s = policy.min_length == policy.max_length
               ? StrCat(policy.min_length, " characters")
               : StrCat(policy.min_length, " to ", policy.max_length, " characters");
  std::vector<std::string> parts;
  if (policy.require_upper) {
    parts.emplace_back("an uppercase letter");
  }
  if (policy.require_lower) {
    parts.emplace_back("a lowercase letter");
  }
  if (policy.require_digit) {
    parts.emplace_back("a digit");
  }
  if (policy.require_symbol) {
    parts.emplace_back("a symbol");
  }
  if (parts.empty()) {
    return s;
  }
  s.append(", including ");
  for (std::size_t i = 0; i < parts.size(); i++) {
    if (i > 0) {
      s.append(parts.size() > 2 ? ", " : " ");
      if (i + 1 == parts.size()) {
        s.append("and ");
      }
    }
    s.append(parts[i]);
  }
  return s;
}

std::string fold_password_case(const std::string& password) {
  std::string s;
  s.reserve(password.size());
  for (const auto ch : password) {
    s.push_back(static_cast<char>(upcase(static_cast<unsigned char>(ch))));
  }
  return s;
}

static bool all_zero(const uint8_t* p, std::size_t len) {
  return std::all_of(p, p + len, [](uint8_t b) { return b == 0; });
}

bool is_valid_user_password(const userrec& u) {
  if (u.pw_hash_version != PASSWORD_HASH_PBKDF2_SHA256 &&
      u.pw_hash_version != PASSWORD_HASH_PBKDF2_SHA256_FOLDED) {
    return false;
  }
  if (u.pw_hash_iterations == 0 || u.pw_hash_iterations > PASSWORD_MAX_ITERATIONS) {
    return false;
  }
  return !all_zero(u.pw_salt, sizeof(u.pw_salt)) && !all_zero(u.pw_hash, sizeof(u.pw_hash));
}

bool has_user_password(const userrec& u) { return is_valid_user_password(u); }

void clear_user_password(userrec& u) {
  u.pw_hash_version = PASSWORD_HASH_NONE;
  u.pw_hash_iterations = 0;
  memset(u.pw_salt, 0, sizeof(u.pw_salt));
  memset(u.pw_hash, 0, sizeof(u.pw_hash));
}

static std::vector<uint8_t> derive(const std::string& password, bool case_folded,
                                   const uint8_t* salt, uint32_t iterations) {
  const auto pw = case_folded ? fold_password_case(password) : password;
  const std::string_view salt_view(reinterpret_cast<const char*>(salt), PASSWORD_SALT_SIZE);
  return crypto::pbkdf2_hmac_sha256(pw, salt_view, iterations, PASSWORD_HASH_SIZE);
}

/** Hashes password into u with a new salt. Does not touch userrec::pw. */
static bool store_hash(userrec& u, const std::string& password, bool case_folded,
                       uint32_t iterations) {
  if (password.empty() || iterations == 0 || iterations > PASSWORD_MAX_ITERATIONS) {
    return false;
  }
  const auto salt = crypto::secure_random_bytes(PASSWORD_SALT_SIZE);
  if (!salt || salt->size() != PASSWORD_SALT_SIZE) {
    LOG(ERROR) << "Unable to read random bytes for a password salt.";
    return false;
  }
  const auto hash = derive(password, case_folded, salt->data(), iterations);
  if (hash.size() != PASSWORD_HASH_SIZE) {
    return false;
  }
  u.pw_hash_version = case_folded ? PASSWORD_HASH_PBKDF2_SHA256_FOLDED : PASSWORD_HASH_PBKDF2_SHA256;
  u.pw_hash_iterations = iterations;
  memcpy(u.pw_salt, salt->data(), sizeof(u.pw_salt));
  memcpy(u.pw_hash, hash.data(), sizeof(u.pw_hash));
  // Never leave a plain text password behind once there is a hash.
  strings::to_char_array(u.pw, legacy_password_filler());
  return true;
}

bool set_user_password(userrec& u, const std::string& password, const password_policy_t& policy) {
  return store_hash(u, password, !policy.case_sensitive, policy.iterations);
}

bool migrate_legacy_password(userrec& u, const std::string& legacy_password,
                             uint32_t iterations) {
  return store_hash(u, legacy_password, true, iterations);
}

bool rehash_user_password(userrec& u, const std::string& password, uint32_t iterations) {
  return store_hash(u, password, u.pw_hash_version == PASSWORD_HASH_PBKDF2_SHA256_FOLDED,
                    iterations);
}

bool verify_user_password(const userrec& u, const std::string& entered) {
  if (!is_valid_user_password(u) || entered.empty()) {
    return false;
  }
  const auto folded = u.pw_hash_version == PASSWORD_HASH_PBKDF2_SHA256_FOLDED;
  const auto actual = derive(entered, folded, u.pw_salt, u.pw_hash_iterations);
  const std::vector<uint8_t> expected(u.pw_hash, u.pw_hash + sizeof(u.pw_hash));
  return crypto::constant_time_equals(actual, expected);
}

bool legacy_password_matches(const std::string& legacy_password, const std::string& entered) {
  // The legacy input upper cased every character, so an empty userrec::pw
  // only ever matched an empty entry. Keep that.
  return crypto::constant_time_equals(fold_password_case(legacy_password),
                                      fold_password_case(entered));
}

password_check_t check_user_password(const userrec& u, const std::string& entered,
                                     const password_policy_t& policy) {
  password_check_t r{};
  if (has_user_password(u)) {
    r.source = password_source_t::hashed;
    r.ok = verify_user_password(u, entered);
    r.needs_rehash = r.ok && u.pw_hash_iterations < policy.iterations;
    r.hash_case_folded = r.ok && u.pw_hash_version == PASSWORD_HASH_PBKDF2_SHA256_FOLDED;
    return r;
  }
  r.source = password_source_t::legacy;
  r.ok = legacy_password_matches(std::string(u.pw, strnlen(u.pw, sizeof(u.pw))), entered);
  return r;
}

logon_password_action_t logon_password_action(const password_policy_t& policy,
                                              const std::string& password,
                                              const password_check_t& check) {
  // A legacy password and a case folded hash both accept any case, so check
  // the rules against what is actually stored, not the case that was typed.
  const auto folded = check.source == password_source_t::legacy || check.hash_case_folded;
  if (!password_meets_policy(policy, folded ? fold_password_case(password) : password)) {
    if (policy.force_upgrade) {
      return logon_password_action_t::require_upgrade;
    }
    if (policy.prompt_upgrade) {
      return logon_password_action_t::offer_upgrade;
    }
  }
  if (check.source == password_source_t::legacy) {
    return logon_password_action_t::migrate;
  }
  return check.needs_rehash ? logon_password_action_t::rehash : logon_password_action_t::none;
}

std::string user_password_edit_text(const userrec& u) {
  if (has_user_password(u)) {
    return {};
  }
  return std::string(u.pw, strnlen(u.pw, sizeof(u.pw)));
}

std::string user_password_display_text(const userrec& u) {
  if (has_user_password(u)) {
    return "(hashed)";
  }
  return std::string(u.pw, strnlen(u.pw, sizeof(u.pw)));
}

bool user_password_edit_is_new(const userrec& u, const std::string& edited) {
  if (edited.empty()) {
    return false;
  }
  return has_user_password(u) || edited != user_password_edit_text(u);
}

std::string legacy_password_filler() {
  static constexpr char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  constexpr auto num_chars = sizeof(chars) - 1;
  std::vector<uint8_t> bytes(LEGACY_PASSWORD_MAX_LENGTH);
  if (!crypto::secure_random_bytes(bytes.data(), bytes.size())) {
    std::random_device rd;
    for (auto& b : bytes) {
      b = static_cast<uint8_t>(rd());
    }
  }
  std::string s;
  for (const auto b : bytes) {
    s.push_back(chars[b % num_chars]);
  }
  return s;
}

} // namespace wwiv::sdk
