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

#include "core/crypto.h"
#include <string>
#include <vector>

using namespace wwiv::core::crypto;

namespace {

std::string pbkdf2_hex(std::string_view password, std::string_view salt, uint32_t iterations,
                       std::size_t len) {
  return to_hex(pbkdf2_hmac_sha256(password, salt, iterations, len));
}

} // namespace

// FIPS 180-4 / NIST CSRC example values.
TEST(CryptoTest, Sha256_Empty) {
  EXPECT_EQ("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", to_hex(sha256("")));
}

TEST(CryptoTest, Sha256_Abc) {
  EXPECT_EQ("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
            to_hex(sha256("abc")));
}

TEST(CryptoTest, Sha256_TwoBlocks) {
  EXPECT_EQ("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
            to_hex(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")));
}

TEST(CryptoTest, Sha256_MillionA_Incremental) {
  Sha256 s;
  const std::string chunk(1000, 'a');
  for (int i = 0; i < 1000; i++) {
    s.update(chunk);
  }
  EXPECT_EQ("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", to_hex(s.finish()));
}

TEST(CryptoTest, Sha256_SplitUpdatesMatchOneShot) {
  const std::string text(200, 'x');
  for (std::size_t split = 0; split <= text.size(); split += 7) {
    Sha256 s;
    s.update(std::string_view(text).substr(0, split));
    s.update(std::string_view(text).substr(split));
    EXPECT_EQ(to_hex(sha256(text)), to_hex(s.finish())) << "split: " << split;
  }
}

// RFC 4231 test cases 1, 2, and 6.
TEST(CryptoTest, HmacSha256_Rfc4231) {
  EXPECT_EQ("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
            to_hex(hmac_sha256(std::string(20, '\x0b'), "Hi There")));
  EXPECT_EQ("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
            to_hex(hmac_sha256("Jefe", "what do ya want for nothing?")));
  EXPECT_EQ("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54",
            to_hex(hmac_sha256(std::string(131, '\xaa'),
                               "Test Using Larger Than Block-Size Key - Hash Key First")));
}

// The RFC 6070 inputs, with the PBKDF2-HMAC-SHA256 results.
TEST(CryptoTest, Pbkdf2HmacSha256_Rfc6070Inputs) {
  EXPECT_EQ("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b",
            pbkdf2_hex("password", "salt", 1, 32));
  EXPECT_EQ("ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43",
            pbkdf2_hex("password", "salt", 2, 32));
  EXPECT_EQ("c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a",
            pbkdf2_hex("password", "salt", 4096, 32));
  EXPECT_EQ(
      "348c89dbcbd32b2f32d814b8116e84cf2b17347ebc1800181c4e2a1fb8dd53e1c635518c7dac47e9",
      pbkdf2_hex("passwordPASSWORDpassword", "saltSALTsaltSALTsaltSALTsaltSALTsalt", 4096, 40));
  using namespace std::string_view_literals;
  EXPECT_EQ("89b69d0516f829893c696226650a8687", pbkdf2_hex("pass\0word"sv, "sa\0lt"sv, 4096, 16));
}

// RFC 7914 section 11.
TEST(CryptoTest, Pbkdf2HmacSha256_Rfc7914) {
  EXPECT_EQ("55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc49ca9cccf179b645991664"
            "b39d77ef317c71b845b1e30bd509112041d3a19783",
            pbkdf2_hex("passwd", "salt", 1, 64));
  EXPECT_EQ("4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56a1d425a1225833549adb84"
            "1b51c9b3176a272bdebba1d078478f62b397f33c8d",
            pbkdf2_hex("Password", "NaCl", 80000, 64));
}

TEST(CryptoTest, Pbkdf2HmacSha256_ZeroIterationsOrLength) {
  EXPECT_TRUE(pbkdf2_hmac_sha256("password", "salt", 0, 32).empty());
  EXPECT_TRUE(pbkdf2_hmac_sha256("password", "salt", 1, 0).empty());
}

TEST(CryptoTest, ConstantTimeEquals) {
  EXPECT_TRUE(constant_time_equals("", ""));
  EXPECT_TRUE(constant_time_equals("abc", "abc"));
  EXPECT_FALSE(constant_time_equals("abc", "abd"));
  EXPECT_FALSE(constant_time_equals("abc", "ab"));
  EXPECT_FALSE(constant_time_equals("abc", "ABC"));
  EXPECT_TRUE(constant_time_equals(std::vector<uint8_t>{1, 2, 3}, std::vector<uint8_t>{1, 2, 3}));
  EXPECT_FALSE(constant_time_equals(std::vector<uint8_t>{1, 2, 3}, std::vector<uint8_t>{1, 2, 4}));
}

TEST(CryptoTest, SecureRandomBytes) {
  const auto a = secure_random_bytes(32);
  const auto b = secure_random_bytes(32);
  ASSERT_TRUE(a.has_value());
  ASSERT_TRUE(b.has_value());
  EXPECT_EQ(32u, a->size());
  // 2^-256 chance of a false failure.
  EXPECT_NE(*a, *b);
  EXPECT_NE(std::vector<uint8_t>(32, 0), *a);
}

TEST(CryptoTest, Hex_RoundTrip) {
  const std::vector<uint8_t> bytes{0x00, 0x01, 0xab, 0xff};
  EXPECT_EQ("0001abff", to_hex(bytes));
  EXPECT_EQ(bytes, from_hex("0001abff").value());
  EXPECT_EQ(bytes, from_hex("0001ABFF").value());
  EXPECT_FALSE(from_hex("abc").has_value());
  EXPECT_FALSE(from_hex("zz").has_value());
  EXPECT_TRUE(from_hex("").value().empty());
}
