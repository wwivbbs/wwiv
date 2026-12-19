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
#include "gtest/gtest.h"

#include "core/inifile.h"
#include "core/test/file_helper.h"
#include "core/strings.h"
#include "sdk/user.h"
#include "sdk/user_password.h"
#include <cstddef>
#include <cstring>
#include <string>

using namespace wwiv::core;
using namespace wwiv::core::test;
using namespace wwiv::sdk;

namespace {

// Keep the tests fast; the iteration count does not change the logic.
constexpr uint32_t kTestIterations = 1000;

password_policy_t test_policy() {
  password_policy_t p{};
  p.iterations = kTestIterations;
  return p;
}

} // namespace

class UserPasswordTest : public testing::Test {
protected:
  password_policy_t policy_from_ini(const std::string& contents) {
    const auto path = helper_.CreateTempFile("wwiv.ini", "[WWIV]\n" + contents);
    const IniFile ini(path, {"WWIV"});
    return password_policy_from_ini(ini);
  }

  FileHelper helper_;
};

TEST_F(UserPasswordTest, Policy_Defaults) {
  const auto p = policy_from_ini("");
  EXPECT_EQ(3, p.min_length);
  EXPECT_EQ(64, p.max_length);
  EXPECT_TRUE(p.case_sensitive);
  EXPECT_FALSE(p.require_upper);
  EXPECT_FALSE(p.require_lower);
  EXPECT_FALSE(p.require_digit);
  EXPECT_FALSE(p.require_symbol);
  EXPECT_TRUE(p.prompt_upgrade);
  EXPECT_FALSE(p.force_upgrade);
  EXPECT_EQ(PASSWORD_DEFAULT_ITERATIONS, p.iterations);
}

TEST_F(UserPasswordTest, Policy_FromIni) {
  const auto p = policy_from_ini("PW_MIN_LENGTH=10\nPW_MAX_LENGTH=32\nPW_REQUIRE_UPPER=Y\n"
                                 "PW_REQUIRE_LOWER=Y\nPW_REQUIRE_DIGIT=Y\nPW_REQUIRE_SYMBOL=Y\n"
                                 "PW_PROMPT_UPGRADE=N\nPW_FORCE_UPGRADE=Y\n"
                                 "PW_HASH_ITERATIONS=200000\n");
  EXPECT_EQ(10, p.min_length);
  EXPECT_EQ(32, p.max_length);
  EXPECT_TRUE(p.require_upper);
  EXPECT_TRUE(p.require_lower);
  EXPECT_TRUE(p.require_digit);
  EXPECT_TRUE(p.require_symbol);
  EXPECT_FALSE(p.prompt_upgrade);
  EXPECT_TRUE(p.force_upgrade);
  EXPECT_EQ(200000u, p.iterations);
}

TEST_F(UserPasswordTest, Policy_Clamped) {
  auto p = policy_from_ini("PW_MIN_LENGTH=0\nPW_MAX_LENGTH=4\nPW_HASH_ITERATIONS=5\n");
  EXPECT_EQ(1, p.min_length);
  EXPECT_EQ(PASSWORD_MAX_LENGTH_FLOOR, p.max_length);
  EXPECT_EQ(PASSWORD_MIN_ITERATIONS, p.iterations);

  p = policy_from_ini("PW_MIN_LENGTH=500\nPW_MAX_LENGTH=500\n");
  EXPECT_EQ(PASSWORD_MAX_LENGTH_CEILING, p.max_length);
  EXPECT_EQ(PASSWORD_MAX_LENGTH_CEILING, p.min_length);
}

TEST_F(UserPasswordTest, Policy_CaseInsensitiveCanNotRequireLower) {
  const auto p = policy_from_ini("PW_CASE_SENSITIVE=N\nPW_REQUIRE_LOWER=Y\n");
  EXPECT_FALSE(p.case_sensitive);
  EXPECT_FALSE(p.require_lower);
}

TEST(UserPasswordPolicyTest, DefaultPolicy_MatchesLegacyRules) {
  const password_policy_t p{};
  EXPECT_FALSE(password_meets_policy(p, ""));
  EXPECT_FALSE(password_meets_policy(p, "AB"));
  EXPECT_TRUE(password_meets_policy(p, "ABC"));
  EXPECT_TRUE(password_meets_policy(p, "PASSWORD"));
  EXPECT_TRUE(password_meets_policy(p, std::string(64, 'x')));
  EXPECT_FALSE(password_meets_policy(p, std::string(65, 'x')));
}

TEST(UserPasswordPolicyTest, Complexity) {
  password_policy_t p{};
  p.min_length = 8;
  p.require_upper = true;
  p.require_lower = true;
  p.require_digit = true;
  p.require_symbol = true;
  EXPECT_EQ(5u, password_policy_errors(p, "").size());
  EXPECT_EQ(3u, password_policy_errors(p, "PASSWORD").size());
  EXPECT_EQ(2u, password_policy_errors(p, "Password").size());
  EXPECT_EQ(1u, password_policy_errors(p, "Password1").size());
  EXPECT_TRUE(password_meets_policy(p, "Password1!"));
  EXPECT_TRUE(password_meets_policy(p, "Pass word1"));
}

TEST(UserPasswordPolicyTest, CaseInsensitive_FoldsBeforeChecking) {
  password_policy_t p{};
  p.case_sensitive = false;
  p.require_upper = true;
  EXPECT_TRUE(password_meets_policy(p, "lower"));
}

TEST(UserPasswordPolicyTest, Description) {
  password_policy_t p{};
  EXPECT_EQ("3 to 64 characters", password_policy_description(p));
  p.require_digit = true;
  EXPECT_EQ("3 to 64 characters, including a digit", password_policy_description(p));
  p.require_upper = true;
  EXPECT_EQ("3 to 64 characters, including an uppercase letter and a digit",
            password_policy_description(p));
  p.require_symbol = true;
  EXPECT_EQ("3 to 64 characters, including an uppercase letter, a digit, and a symbol",
            password_policy_description(p));
  p.min_length = 8;
  p.max_length = 8;
  EXPECT_EQ("8 characters, including an uppercase letter, a digit, and a symbol",
            password_policy_description(p));
}

TEST(UserPasswordPolicyTest, DescriptionWrapsOnWordBoundaries) {
  password_policy_t p{};
  p.min_length = 8;
  p.require_upper = true;
  p.require_lower = true;
  p.require_digit = true;
  const auto description = password_policy_description(p);
  EXPECT_EQ("8 to 64 characters, including an uppercase letter, a lowercase letter, and a digit",
            description);
  // Width of an 80 column screen less one, less the "Rules: " label.
  const auto lines = wwiv::strings::WordWrap(description, 79 - 7);
  ASSERT_EQ(2u, lines.size());
  EXPECT_EQ("8 to 64 characters, including an uppercase letter, a lowercase letter,", lines.at(0));
  EXPECT_EQ("and a digit", lines.at(1));
  for (const auto& line : lines) {
    EXPECT_LE(line.size(), 72u);
  }
}

TEST(UserPasswordPolicyTest, FoldCase) {
  EXPECT_EQ("PASS WORD1!", fold_password_case("Pass word1!"));
}

namespace {

userrec zeroed_record() {
  userrec u{};
  memset(&u, 0, sizeof(u));
  return u;
}

std::string pw_of(const userrec& u) { return std::string(u.pw, strnlen(u.pw, sizeof(u.pw))); }

bool is_filler(const std::string& s) {
  if (s.size() != 8) {
    return false;
  }
  for (const auto c : s) {
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
      return false;
    }
  }
  return true;
}

} // namespace

TEST(UserPasswordLayoutTest, UserRecIs1024Bytes) {
  EXPECT_EQ(1024u, sizeof(userrec));
}

TEST(UserPasswordLayoutTest, HashFieldsAre53BytesInResGp) {
  EXPECT_EQ(1u, sizeof(userrec::pw_hash_version));
  EXPECT_EQ(4u, sizeof(userrec::pw_hash_iterations));
  EXPECT_EQ(16u, sizeof(userrec::pw_salt));
  EXPECT_EQ(32u, sizeof(userrec::pw_hash));
  EXPECT_EQ(41u, sizeof(userrec::res_gp));
  // 1 + 4 + 16 + 32 + 41 == the 94 bytes res_gp used to be.
  EXPECT_EQ(94u, 1 + 4 + 16 + 32 + sizeof(userrec::res_gp));

  const auto version = offsetof(userrec, pw_hash_version);
  EXPECT_EQ(version + 1, offsetof(userrec, pw_hash_iterations));
  EXPECT_EQ(version + 5, offsetof(userrec, pw_salt));
  EXPECT_EQ(version + 21, offsetof(userrec, pw_hash));
  EXPECT_EQ(version + 53, offsetof(userrec, res_gp));
  EXPECT_EQ(offsetof(userrec, qwk_max_msgs), offsetof(userrec, res_gp) + 41);
  // The hash starts where last_address ends, which is where res_gp always started.
  EXPECT_EQ(offsetof(userrec, last_address) + sizeof(userrec::last_address), version);
}

TEST(UserPasswordLayoutTest, ZeroedRecord_HasNoHash) {
  const auto u = zeroed_record();
  EXPECT_EQ(PASSWORD_HASH_NONE, u.pw_hash_version);
  EXPECT_FALSE(has_user_password(u));
  EXPECT_FALSE(is_valid_user_password(u));
}

TEST(UserPasswordLayoutTest, UserZeroUserData_ClearsHash) {
  User user;
  EXPECT_FALSE(has_user_password(user.data));
  ASSERT_TRUE(set_user_password(user.data, "Secret Pass 1", test_policy()));
  EXPECT_TRUE(has_user_password(user.data));
  user.ZeroUserData();
  EXPECT_FALSE(has_user_password(user.data));
  EXPECT_EQ(0u, user.data.pw_hash_iterations);
  EXPECT_EQ(0, user.data.pw_salt[0] | user.data.pw_hash[0]);
}

TEST(UserPasswordLayoutTest, UserFixUp_KeepsHash) {
  User user;
  ASSERT_TRUE(set_user_password(user.data, "Secret Pass 1", test_policy()));
  const auto before = user.data;
  user.FixUp();
  EXPECT_EQ(before.pw_hash_version, user.data.pw_hash_version);
  EXPECT_EQ(before.pw_hash_iterations, user.data.pw_hash_iterations);
  EXPECT_EQ(0, memcmp(before.pw_salt, user.data.pw_salt, sizeof(before.pw_salt)));
  EXPECT_EQ(0, memcmp(before.pw_hash, user.data.pw_hash, sizeof(before.pw_hash)));
  EXPECT_TRUE(verify_user_password(user.data, "Secret Pass 1"));
}

TEST(UserPasswordHashTest, SetAndVerify_CaseSensitive) {
  auto u = zeroed_record();
  ASSERT_TRUE(set_user_password(u, "Secret Pass 1", test_policy()));
  EXPECT_EQ(PASSWORD_HASH_PBKDF2_SHA256, u.pw_hash_version);
  EXPECT_EQ(kTestIterations, u.pw_hash_iterations);
  EXPECT_TRUE(is_valid_user_password(u));
  EXPECT_TRUE(verify_user_password(u, "Secret Pass 1"));
  EXPECT_FALSE(verify_user_password(u, "SECRET PASS 1"));
  EXPECT_FALSE(verify_user_password(u, "Secret Pass"));
  EXPECT_FALSE(verify_user_password(u, ""));
}

TEST(UserPasswordHashTest, SetAndVerify_CaseInsensitivePolicy) {
  auto u = zeroed_record();
  auto policy = test_policy();
  policy.case_sensitive = false;
  ASSERT_TRUE(set_user_password(u, "MixedCase", policy));
  EXPECT_EQ(PASSWORD_HASH_PBKDF2_SHA256_FOLDED, u.pw_hash_version);
  EXPECT_TRUE(verify_user_password(u, "mixedcase"));
  EXPECT_TRUE(verify_user_password(u, "MIXEDCASE"));
  EXPECT_FALSE(verify_user_password(u, "mixedcases"));
}

TEST(UserPasswordHashTest, Set_ScrubsLegacyPassword) {
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  ASSERT_TRUE(set_user_password(u, "Another Secret", test_policy()));
  EXPECT_TRUE(is_filler(pw_of(u))) << pw_of(u);
  EXPECT_NE("SECRET", pw_of(u));
}

TEST(UserPasswordHashTest, SaltIsRandomAndPerUser) {
  auto a = zeroed_record();
  auto b = zeroed_record();
  ASSERT_TRUE(set_user_password(a, "same", test_policy()));
  ASSERT_TRUE(set_user_password(b, "same", test_policy()));
  EXPECT_NE(0, memcmp(a.pw_salt, b.pw_salt, sizeof(a.pw_salt)));
  EXPECT_NE(0, memcmp(a.pw_hash, b.pw_hash, sizeof(a.pw_hash)));
  // A hash copied to another user does not verify against that user's salt.
  memcpy(b.pw_hash, a.pw_hash, sizeof(b.pw_hash));
  EXPECT_FALSE(verify_user_password(b, "same"));
}

TEST(UserPasswordHashTest, EmptyPasswordNotHashed) {
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  EXPECT_FALSE(set_user_password(u, "", test_policy()));
  // The user record is left alone.
  EXPECT_FALSE(has_user_password(u));
  EXPECT_EQ("SECRET", pw_of(u));
}

TEST(UserPasswordHashTest, BadIterationsNotHashed) {
  auto u = zeroed_record();
  auto policy = test_policy();
  policy.iterations = 0;
  EXPECT_FALSE(set_user_password(u, "secret", policy));
  policy.iterations = PASSWORD_MAX_ITERATIONS + 1;
  EXPECT_FALSE(set_user_password(u, "secret", policy));
  EXPECT_FALSE(has_user_password(u));
}

TEST(UserPasswordHashTest, LongPassword) {
  auto u = zeroed_record();
  const std::string pw(128, 'z');
  ASSERT_TRUE(set_user_password(u, pw, test_policy()));
  EXPECT_TRUE(verify_user_password(u, pw));
  EXPECT_FALSE(verify_user_password(u, std::string(127, 'z')));
}

TEST(UserPasswordHashTest, Clear) {
  auto u = zeroed_record();
  ASSERT_TRUE(set_user_password(u, "secret", test_policy()));
  clear_user_password(u);
  EXPECT_FALSE(has_user_password(u));
  EXPECT_EQ(0u, u.pw_hash_iterations);
  for (const auto b : u.pw_salt) {
    EXPECT_EQ(0, b);
  }
  for (const auto b : u.pw_hash) {
    EXPECT_EQ(0, b);
  }
}

TEST(UserPasswordHashTest, HashOnlyTouchesTheHashFieldsAndPw) {
  auto u = zeroed_record();
  memset(u.res_gp, 0x5a, sizeof(u.res_gp));
  u.qwk_max_msgs = 1234;
  u.sl = 50;
  memcpy(u.name, "TESTER", 7);
  ASSERT_TRUE(set_user_password(u, "secret", test_policy()));
  for (const auto c : u.res_gp) {
    EXPECT_EQ(0x5a, c);
  }
  EXPECT_EQ(1234, u.qwk_max_msgs);
  EXPECT_EQ(50, u.sl);
  EXPECT_STREQ("TESTER", reinterpret_cast<const char*>(u.name));
}

TEST(UserPasswordHashTest, Legacy_IgnoresCase) {
  EXPECT_TRUE(legacy_password_matches("SECRET", "secret"));
  EXPECT_TRUE(legacy_password_matches("SECRET", "SeCrEt"));
  EXPECT_FALSE(legacy_password_matches("SECRET", "secrets"));
  EXPECT_FALSE(legacy_password_matches("SECRET", ""));
}

TEST(UserPasswordHashTest, Filler) {
  const auto a = legacy_password_filler();
  const auto b = legacy_password_filler();
  EXPECT_EQ(8u, a.size());
  EXPECT_NE(a, b);
  EXPECT_TRUE(is_filler(a));
}

TEST(UserPasswordCheckTest, Legacy_WhenNoHash) {
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  const auto policy = test_policy();
  auto r = check_user_password(u, "secret", policy);
  EXPECT_TRUE(r.ok);
  EXPECT_EQ(password_source_t::legacy, r.source);
  EXPECT_FALSE(r.needs_rehash);
  EXPECT_TRUE(check_user_password(u, "SECRET", policy).ok);
  EXPECT_FALSE(check_user_password(u, "SECRETS", policy).ok);
  EXPECT_FALSE(check_user_password(u, "", policy).ok);
}

TEST(UserPasswordCheckTest, Hash_WinsOverLegacy) {
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "OLDPW");
  const auto policy = test_policy();
  ASSERT_TRUE(set_user_password(u, "New Secret", policy));
  const auto r = check_user_password(u, "New Secret", policy);
  EXPECT_TRUE(r.ok);
  EXPECT_EQ(password_source_t::hashed, r.source);
  EXPECT_FALSE(r.needs_rehash);
  // The old password, and the filler now in userrec::pw, no longer work.
  EXPECT_FALSE(check_user_password(u, "OLDPW", policy).ok);
  EXPECT_FALSE(check_user_password(u, pw_of(u), policy).ok);
}

TEST(UserPasswordCheckTest, WrongPassword) {
  auto u = zeroed_record();
  const auto policy = test_policy();
  ASSERT_TRUE(set_user_password(u, "Right Password", policy));
  const auto r = check_user_password(u, "Wrong Password", policy);
  EXPECT_FALSE(r.ok);
  EXPECT_FALSE(r.needs_rehash);
  EXPECT_EQ(password_source_t::hashed, r.source);
  EXPECT_FALSE(check_user_password(u, "", policy).ok);
}

TEST(UserPasswordCheckTest, NeedsRehash_WhenIterationsRaised) {
  auto u = zeroed_record();
  auto policy = test_policy();
  ASSERT_TRUE(set_user_password(u, "New Secret", policy));
  policy.iterations = kTestIterations * 2;
  auto r = check_user_password(u, "New Secret", policy);
  EXPECT_TRUE(r.ok);
  EXPECT_TRUE(r.needs_rehash);
  // A wrong password never asks for a rehash.
  EXPECT_FALSE(check_user_password(u, "Wrong", policy).needs_rehash);

  ASSERT_TRUE(rehash_user_password(u, "New Secret", policy.iterations));
  EXPECT_EQ(policy.iterations, u.pw_hash_iterations);
  r = check_user_password(u, "New Secret", policy);
  EXPECT_TRUE(r.ok);
  EXPECT_FALSE(r.needs_rehash);
}

TEST(UserPasswordCheckTest, Rehash_KeepsCaseFolding) {
  auto u = zeroed_record();
  ASSERT_TRUE(migrate_legacy_password(u, "SECRET", kTestIterations));
  ASSERT_TRUE(rehash_user_password(u, "secret", kTestIterations * 2));
  EXPECT_EQ(PASSWORD_HASH_PBKDF2_SHA256_FOLDED, u.pw_hash_version);
  EXPECT_TRUE(verify_user_password(u, "SeCrEt"));
}

TEST(UserPasswordCheckTest, MigrateLegacy_KeepsIgnoringCase_AndScrubsLegacy) {
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  const auto policy = test_policy();
  ASSERT_TRUE(migrate_legacy_password(u, "SECRET", kTestIterations));
  EXPECT_EQ(PASSWORD_HASH_PBKDF2_SHA256_FOLDED, u.pw_hash_version);
  EXPECT_TRUE(is_filler(pw_of(u)));
  EXPECT_NE("SECRET", pw_of(u));
  EXPECT_TRUE(check_user_password(u, "secret", policy).ok);
  EXPECT_TRUE(check_user_password(u, "SECRET", policy).ok);
  EXPECT_FALSE(check_user_password(u, "SECRET1", policy).ok);
}

TEST(UserPasswordCheckTest, MigrateLegacy_FailureLeavesLegacyPassword) {
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  EXPECT_FALSE(migrate_legacy_password(u, "SECRET", 0));
  EXPECT_FALSE(has_user_password(u));
  EXPECT_EQ("SECRET", pw_of(u));
  EXPECT_TRUE(check_user_password(u, "SECRET", test_policy()).ok);
}

TEST(UserPasswordCheckTest, InvalidHashFields_AreTreatedAsNoHash_AndLegacyStillWorks) {
  const auto policy = test_policy();
  auto good = zeroed_record();
  ASSERT_TRUE(set_user_password(good, "Right Password", policy));
  EXPECT_TRUE(has_user_password(good));

  // Anything that is not a known version, a sane iteration count, and a
  // non-zero salt and hash is not a hash, so it can not lock out a user whose
  // record has leftover bytes where the hash now is.
  const auto expect_no_hash = [&](userrec u, const char* what) {
    wwiv::strings::to_char_array(u.pw, "SECRET");
    EXPECT_FALSE(has_user_password(u)) << what;
    EXPECT_FALSE(is_valid_user_password(u)) << what;
    EXPECT_FALSE(verify_user_password(u, "Right Password")) << what;
    const auto r = check_user_password(u, "secret", policy);
    EXPECT_TRUE(r.ok) << what;
    EXPECT_EQ(password_source_t::legacy, r.source) << what;
    EXPECT_FALSE(check_user_password(u, "Right Password", policy).ok) << what;
  };

  auto u = good;
  u.pw_hash_version = 3;
  expect_no_hash(u, "unknown version 3");
  u = good;
  u.pw_hash_version = 0xff;
  expect_no_hash(u, "unknown version 255");
  u = good;
  u.pw_hash_iterations = 0;
  expect_no_hash(u, "zero iterations");
  u = good;
  u.pw_hash_iterations = PASSWORD_MAX_ITERATIONS + 1;
  expect_no_hash(u, "too many iterations");
  u = good;
  u.pw_hash_iterations = 0xffffffffu;
  expect_no_hash(u, "huge iterations");
  u = good;
  memset(u.pw_salt, 0, sizeof(u.pw_salt));
  expect_no_hash(u, "zero salt");
  u = good;
  memset(u.pw_hash, 0, sizeof(u.pw_hash));
  expect_no_hash(u, "zero hash");
}

TEST(UserPasswordCheckTest, GarbageInHashFields_DoesNotLockOutLegacyUser) {
  // A record from before the hash existed, with junk where res_gp used to be.
  const auto policy = test_policy();
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  memset(&u.pw_hash_version, 0xa5, offsetof(userrec, res_gp) - offsetof(userrec, pw_hash_version));
  EXPECT_FALSE(has_user_password(u));
  const auto r = check_user_password(u, "secret", policy);
  EXPECT_TRUE(r.ok);
  EXPECT_EQ(password_source_t::legacy, r.source);
}

TEST(UserPasswordCheckTest, CorruptedHashBytes_DoNotVerify) {
  const auto policy = test_policy();
  auto u = zeroed_record();
  ASSERT_TRUE(set_user_password(u, "Right Password", policy));
  u.pw_hash[31] ^= 0x01;
  EXPECT_FALSE(check_user_password(u, "Right Password", policy).ok);
  u.pw_hash[31] ^= 0x01;
  u.pw_salt[0] ^= 0x80;
  EXPECT_FALSE(check_user_password(u, "Right Password", policy).ok);
  u.pw_salt[0] ^= 0x80;
  EXPECT_TRUE(check_user_password(u, "Right Password", policy).ok);
}

TEST(UserPasswordCheckTest, RecordSurvivesBinaryRoundTrip) {
  const auto policy = test_policy();
  auto u = zeroed_record();
  ASSERT_TRUE(set_user_password(u, "Right Password", policy));
  // user.lst is just the raw 1024 byte record.
  std::vector<char> bytes(sizeof(userrec));
  memcpy(bytes.data(), &u, sizeof(userrec));
  userrec v{};
  memcpy(&v, bytes.data(), sizeof(userrec));
  EXPECT_TRUE(check_user_password(v, "Right Password", policy).ok);
  EXPECT_FALSE(check_user_password(v, "right password", policy).ok);
}

TEST(UserPasswordLogonActionTest, LegacyStrongEnough_MigratesWithoutAsking) {
  const password_policy_t p{};
  const password_check_t legacy{true, password_source_t::legacy, false};
  EXPECT_EQ(logon_password_action_t::migrate, logon_password_action(p, "SECRET", legacy));
}

TEST(UserPasswordLogonActionTest, LegacyWeak_OffersUpgrade_UserMayLeaveUnchanged) {
  password_policy_t p{};
  p.min_length = 8;
  const password_check_t legacy{true, password_source_t::legacy, false};
  // offer_upgrade lets the user leave the password unchanged, and it is not
  // migrated, so they are asked again at the next logon.
  EXPECT_EQ(logon_password_action_t::offer_upgrade, logon_password_action(p, "SECRET", legacy));
}

TEST(UserPasswordLogonActionTest, LegacyWeak_Forced) {
  password_policy_t p{};
  p.min_length = 8;
  p.force_upgrade = true;
  const password_check_t legacy{true, password_source_t::legacy, false};
  EXPECT_EQ(logon_password_action_t::require_upgrade, logon_password_action(p, "SECRET", legacy));
}

TEST(UserPasswordLogonActionTest, LegacyWeak_PromptOff_StillMigrates) {
  password_policy_t p{};
  p.min_length = 8;
  p.prompt_upgrade = false;
  const password_check_t legacy{true, password_source_t::legacy, false};
  EXPECT_EQ(logon_password_action_t::migrate, logon_password_action(p, "SECRET", legacy));
}

TEST(UserPasswordLogonActionTest, LegacyWeak_LeftUnchanged_StaysLegacyAndIsAskedAgain) {
  password_policy_t p{};
  p.min_length = 8;
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  // The user answers N to the upgrade prompt, so nothing is written.
  for (auto logon = 0; logon < 3; logon++) {
    const auto check = check_user_password(u, "secret", p);
    ASSERT_TRUE(check.ok);
    EXPECT_EQ(logon_password_action_t::offer_upgrade, logon_password_action(p, "secret", check));
    EXPECT_FALSE(has_user_password(u));
    EXPECT_EQ("SECRET", pw_of(u));
  }
}

TEST(UserPasswordLogonActionTest, Hashed) {
  password_policy_t p{};
  const password_check_t current{true, password_source_t::hashed, false};
  const password_check_t old{true, password_source_t::hashed, true};
  EXPECT_EQ(logon_password_action_t::none, logon_password_action(p, "Secret", current));
  EXPECT_EQ(logon_password_action_t::rehash, logon_password_action(p, "Secret", old));
  p.require_digit = true;
  EXPECT_EQ(logon_password_action_t::offer_upgrade, logon_password_action(p, "Secret", current));
}

TEST(UserPasswordLogonActionTest, Legacy_PolicyIsCheckedAgainstTheFoldedPassword) {
  // PW_CASE_SENSITIVE=Y, require upper and lower, forced upgrade. The stored
  // legacy password is SECRET12, and the user types it as Secret12. The legacy
  // check ignores case, so the user is not really using a mixed case password.
  password_policy_t p{};
  p.case_sensitive = true;
  p.require_upper = true;
  p.require_lower = true;
  p.force_upgrade = true;

  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET12");
  const auto check = check_user_password(u, "Secret12", p);
  ASSERT_TRUE(check.ok);
  EXPECT_EQ(password_source_t::legacy, check.source);
  // As typed, it would pass the rules.
  EXPECT_TRUE(password_meets_policy(p, "Secret12"));
  EXPECT_EQ(logon_password_action_t::require_upgrade, logon_password_action(p, "Secret12", check));
  // Typed in the stored case it is forced too, and nothing is migrated.
  const auto exact = check_user_password(u, "SECRET12", p);
  ASSERT_TRUE(exact.ok);
  EXPECT_EQ(logon_password_action_t::require_upgrade, logon_password_action(p, "SECRET12", exact));
}

TEST(UserPasswordLogonActionTest, Legacy_MixedCaseScenario_PromptOnly) {
  password_policy_t p{};
  p.require_upper = true;
  p.require_lower = true;
  p.prompt_upgrade = true;
  p.force_upgrade = false;
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET12");
  const auto check = check_user_password(u, "sEcReT12", p);
  ASSERT_TRUE(check.ok);
  EXPECT_EQ(logon_password_action_t::offer_upgrade, logon_password_action(p, "sEcReT12", check));
}

TEST(UserPasswordLogonActionTest, Legacy_ThatMeetsPolicyFolded_StillMigrates) {
  // Upper case only is enough when only an uppercase letter is required.
  password_policy_t p{};
  p.require_upper = true;
  p.force_upgrade = true;
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET12");
  const auto check = check_user_password(u, "secret12", p);
  ASSERT_TRUE(check.ok);
  EXPECT_EQ(logon_password_action_t::migrate, logon_password_action(p, "secret12", check));
}

TEST(UserPasswordLogonActionTest, FoldedHash_PolicyIsCheckedAgainstTheFoldedPassword) {
  password_policy_t p = test_policy();
  p.require_upper = true;
  p.require_lower = true;
  p.force_upgrade = true;

  // A migrated legacy password (version 2) accepts any case.
  auto u = zeroed_record();
  ASSERT_TRUE(migrate_legacy_password(u, "SECRET12", kTestIterations));
  const auto check = check_user_password(u, "Secret12", p);
  ASSERT_TRUE(check.ok);
  EXPECT_EQ(password_source_t::hashed, check.source);
  EXPECT_TRUE(check.hash_case_folded);
  EXPECT_EQ(logon_password_action_t::require_upgrade, logon_password_action(p, "Secret12", check));
}

TEST(UserPasswordLogonActionTest, CaseSensitiveHash_PolicyIsCheckedAsTyped) {
  password_policy_t p = test_policy();
  p.require_upper = true;
  p.require_lower = true;
  p.force_upgrade = true;

  auto u = zeroed_record();
  ASSERT_TRUE(set_user_password(u, "Secret12", p));
  const auto check = check_user_password(u, "Secret12", p);
  ASSERT_TRUE(check.ok);
  EXPECT_FALSE(check.hash_case_folded);
  EXPECT_EQ(logon_password_action_t::none, logon_password_action(p, "Secret12", check));
  // A wrong password is not ok, so it never gets as far as the policy.
  EXPECT_FALSE(check_user_password(u, "SECRET12", p).ok);
}

TEST(UserPasswordLogonActionTest, FoldedHash_FromCaseInsensitivePolicy_NoSpuriousUpgrade) {
  // PW_CASE_SENSITIVE=N already folds before checking the rules.
  auto p = test_policy();
  p.case_sensitive = false;
  p.require_upper = true;
  auto u = zeroed_record();
  ASSERT_TRUE(set_user_password(u, "lowercase1", p));
  const auto check = check_user_password(u, "lowercase1", p);
  ASSERT_TRUE(check.ok);
  EXPECT_TRUE(check.hash_case_folded);
  EXPECT_EQ(logon_password_action_t::none, logon_password_action(p, "lowercase1", check));
}

TEST(UserPasswordEditTest, HashedUser_EditBufferStartsEmpty_DisplayIsHashed) {
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  ASSERT_TRUE(set_user_password(u, "Right Password", test_policy()));
  EXPECT_EQ("", user_password_edit_text(u));
  EXPECT_EQ("(hashed)", user_password_display_text(u));
  // Typing abc into the empty buffer is just abc, not "abcashed)".
  EXPECT_TRUE(user_password_edit_is_new(u, "abc"));
  // An untouched (empty) field does not change the password.
  EXPECT_FALSE(user_password_edit_is_new(u, ""));
  // The old placeholder text is never what is edited.
  EXPECT_NE("(hashed)", user_password_edit_text(u));
}

TEST(UserPasswordEditTest, LegacyUser_ShowsAndEditsTheLegacyPassword) {
  auto u = zeroed_record();
  wwiv::strings::to_char_array(u.pw, "SECRET");
  EXPECT_EQ("SECRET", user_password_edit_text(u));
  EXPECT_EQ("SECRET", user_password_display_text(u));
  EXPECT_FALSE(user_password_edit_is_new(u, "SECRET"));
  EXPECT_FALSE(user_password_edit_is_new(u, ""));
  EXPECT_TRUE(user_password_edit_is_new(u, "NEWPASS"));
}

TEST(UserPasswordEditTest, SettingTheEditedPassword_ReplacesTheHash) {
  const auto policy = test_policy();
  auto u = zeroed_record();
  ASSERT_TRUE(set_user_password(u, "Right Password", policy));
  ASSERT_TRUE(user_password_edit_is_new(u, "abc"));
  ASSERT_TRUE(set_user_password(u, "abc", policy));
  EXPECT_TRUE(check_user_password(u, "abc", policy).ok);
  EXPECT_FALSE(check_user_password(u, "abcashed)", policy).ok);
  EXPECT_FALSE(check_user_password(u, "Right Password", policy).ok);
}
