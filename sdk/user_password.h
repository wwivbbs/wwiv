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
#ifndef INCLUDED_SDK_USER_PASSWORD_H
#define INCLUDED_SDK_USER_PASSWORD_H

#include <cstdint>
#include <string>
#include <vector>

#include "sdk/vardec.h"

namespace wwiv::core {
class IniFile;
}

/**
 * User passwords stored as salted PBKDF2-HMAC-SHA256 hashes in the user
 * record itself, in 53 bytes taken from userrec::res_gp (pw_hash_version,
 * pw_hash_iterations, pw_salt, and pw_hash in sdk/vardec.h). The user record
 * stays 1024 bytes, so user.lst keeps its format.
 *
 * A user whose pw_hash_version is 0 (every record written before this
 * change) still logs in with the legacy plain text userrec::pw, compared
 * without regard to case as WWIV always upper cased it, and is moved to a
 * hash the next time they log in. Once a user has a hash it is the only
 * password checked, and userrec::pw holds random characters that are never
 * compared.
 */
namespace wwiv::sdk {

/** Longest password that fits in the legacy userrec::pw field. */
inline constexpr int LEGACY_PASSWORD_MAX_LENGTH = 8;
/** Shortest and longest values allowed for PW_MAX_LENGTH. */
inline constexpr int PASSWORD_MAX_LENGTH_FLOOR = 8;
inline constexpr int PASSWORD_MAX_LENGTH_CEILING = 128;
/** Default PBKDF2 iteration count for new hashes (PW_HASH_ITERATIONS). */
inline constexpr uint32_t PASSWORD_DEFAULT_ITERATIONS = 210000;
/** Smallest and largest values allowed for PW_HASH_ITERATIONS. */
inline constexpr uint32_t PASSWORD_MIN_ITERATIONS = 10000;
inline constexpr uint32_t PASSWORD_MAX_ITERATIONS = 10000000;

/** userrec::pw_hash_version: the user has no hash, use the legacy userrec::pw. */
inline constexpr uint8_t PASSWORD_HASH_NONE = 0;
/** PBKDF2-HMAC-SHA256 of the password exactly as typed. */
inline constexpr uint8_t PASSWORD_HASH_PBKDF2_SHA256 = 1;
/**
 * PBKDF2-HMAC-SHA256 of the upper cased password, so that it can be typed in
 * any case. Used for migrated legacy passwords and PW_CASE_SENSITIVE=N.
 */
inline constexpr uint8_t PASSWORD_HASH_PBKDF2_SHA256_FOLDED = 2;

/**
 * The password rules from the [WWIV] section of wwiv.ini. The defaults
 * match what WWIV has always allowed, except that passwords may now be longer
 * than 8 characters and are case sensitive.
 */
struct password_policy_t {
  // PW_MIN_LENGTH
  int min_length{3};
  // PW_MAX_LENGTH, clamped to 8..128.
  int max_length{64};
  // PW_CASE_SENSITIVE. When false, new passwords are upper cased like the
  // legacy ones.
  bool case_sensitive{true};
  // PW_REQUIRE_UPPER, PW_REQUIRE_LOWER, PW_REQUIRE_DIGIT, PW_REQUIRE_SYMBOL
  bool require_upper{false};
  bool require_lower{false};
  bool require_digit{false};
  bool require_symbol{false};
  // PW_PROMPT_UPGRADE: offer a new password at logon when the one just
  // entered does not meet these rules.
  bool prompt_upgrade{true};
  // PW_FORCE_UPGRADE: like PW_PROMPT_UPGRADE, but the caller may not skip it.
  bool force_upgrade{false};
  // PW_HASH_ITERATIONS
  uint32_t iterations{PASSWORD_DEFAULT_ITERATIONS};
};

/** Reads the password policy, clamping values to sane ranges. */
[[nodiscard]] password_policy_t password_policy_from_ini(const core::IniFile& ini);

/** Returns one message per rule that password breaks, or an empty list. */
[[nodiscard]] std::vector<std::string> password_policy_errors(const password_policy_t& policy,
                                                              const std::string& password);

/** True if password meets every rule in policy. */
[[nodiscard]] bool password_meets_policy(const password_policy_t& policy,
                                         const std::string& password);

/**
 * Describes the policy for a prompt, for example "8 to 64 characters,
 * including an uppercase letter and a digit".
 */
[[nodiscard]] std::string password_policy_description(const password_policy_t& policy);

/** Upper cases password the same way the legacy password input did. */
[[nodiscard]] std::string fold_password_case(const std::string& password);

/**
 * True if the user has a usable password hash, that is is_valid_user_password.
 * A record whose hash fields hold anything else (for example leftover bytes
 * in what used to be res_gp) is treated as having no hash, so the user keeps
 * logging on with the legacy userrec::pw.
 */
[[nodiscard]] bool has_user_password(const userrec& u);

/**
 * True if the user's hash fields are usable: a known version, an iteration
 * count from 1 to PASSWORD_MAX_ITERATIONS, and a salt and hash that are not
 * all zero.
 */
[[nodiscard]] bool is_valid_user_password(const userrec& u);

/** Clears the hash fields, so the user has no hash again. */
void clear_user_password(userrec& u);

/**
 * Hashes password with a new random salt into the hash fields of u, using
 * the case sensitivity and iteration count from policy, and overwrites the
 * legacy userrec::pw with legacy_password_filler(). Returns false, and leaves
 * u alone, if password is empty or no random bytes were available.
 */
bool set_user_password(userrec& u, const std::string& password, const password_policy_t& policy);

/**
 * Moves a legacy password into the hash fields of u and overwrites the
 * legacy userrec::pw. The hash is case folded so that the user can keep
 * typing it in any case, as before. Returns false, and leaves u alone, on
 * failure.
 */
bool migrate_legacy_password(userrec& u, const std::string& legacy_password, uint32_t iterations);

/**
 * Hashes password again with a new salt and iterations, keeping the user's
 * case folding. For use after check_user_password said needs_rehash.
 */
bool rehash_user_password(userrec& u, const std::string& password, uint32_t iterations);

/** True if entered is the password hashed in u. False if the hash is not valid. */
[[nodiscard]] bool verify_user_password(const userrec& u, const std::string& entered);

/** True if entered matches a legacy userrec::pw, ignoring case. */
[[nodiscard]] bool legacy_password_matches(const std::string& legacy_password,
                                           const std::string& entered);

/** Where the password that was checked came from. */
enum class password_source_t { hashed, legacy };

struct password_check_t {
  bool ok{false};
  password_source_t source{password_source_t::legacy};
  // When ok and hashed, true if it was hashed with fewer iterations than the
  // policy asks for now.
  bool needs_rehash{false};
  // When ok and hashed, true if the hash is of the upper cased password
  // (PASSWORD_HASH_PBKDF2_SHA256_FOLDED), so any case was accepted.
  bool hash_case_folded{false};
};

/**
 * Checks entered against the user's hash if has_user_password, otherwise
 * against the legacy userrec::pw.
 */
[[nodiscard]] password_check_t check_user_password(const userrec& u, const std::string& entered,
                                                   const password_policy_t& policy);

/**
 * What an editor (the wwivconfig user editor) should start the password field
 * with: empty for a user with a hash, so that typing does not overwrite
 * "(hashed)" or any other placeholder, or the legacy userrec::pw otherwise.
 */
[[nodiscard]] std::string user_password_edit_text(const userrec& u);

/** What an editor should show for the password: "(hashed)" or the legacy userrec::pw. */
[[nodiscard]] std::string user_password_display_text(const userrec& u);

/**
 * True if edited, what the sysop left in the password field, is a new
 * password to hash. An empty field or the unchanged legacy password is not,
 * so leaving the field alone never changes the password.
 */
[[nodiscard]] bool user_password_edit_is_new(const userrec& u, const std::string& edited);

/** What to do with the password a user just logged on with. */
enum class logon_password_action_t {
  // Already hashed with the current settings.
  none,
  // A legacy password that meets the policy: hash it without asking.
  migrate,
  // Hashed with fewer iterations than PW_HASH_ITERATIONS: hash it again.
  rehash,
  // Does not meet the policy (PW_PROMPT_UPGRADE=Y): offer a new password.
  // The user may leave it unchanged, and a legacy password then stays where
  // it is so the user is asked again at the next logon.
  offer_upgrade,
  // Does not meet the policy and PW_FORCE_UPGRADE=Y: a new one is required.
  require_upgrade,
};

/**
 * Decides what to do with password after check found it was correct. The
 * policy is checked against the upper cased password when it was only
 * matched without regard to case (a legacy password or a case folded hash),
 * so mixing the case when typing can not satisfy PW_REQUIRE_UPPER or
 * PW_REQUIRE_LOWER.
 */
[[nodiscard]] logon_password_action_t logon_password_action(const password_policy_t& policy,
                                                            const std::string& password,
                                                            const password_check_t& check);

/**
 * Returns 8 random characters to store in userrec::pw once the user has a
 * hash, so that no plain text password is left in user.lst and an
 * older WWIV build can not log the user in with an empty or known password.
 */
[[nodiscard]] std::string legacy_password_filler();

} // namespace wwiv::sdk

#endif
