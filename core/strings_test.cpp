/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2008-2022, WWIV Software Services                */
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

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include "core/strings.h"

using namespace wwiv::strings;

TEST(StringsTest, StripColors) {
  EXPECT_EQ(std::string(""), stripcolors(std::string("")));
  EXPECT_EQ(std::string("|"), stripcolors(std::string("|")));
  EXPECT_EQ(std::string("|0"), stripcolors(std::string("|0")));
  EXPECT_EQ(std::string("12345"), stripcolors(std::string("12345")));
  EXPECT_EQ(std::string("abc"), stripcolors(std::string("abc")));
  EXPECT_EQ(std::string("1 abc"), stripcolors(std::string("\x031 abc")));
  EXPECT_EQ(std::string("\x03 abc"), stripcolors(std::string("\x03 abc")));
  EXPECT_EQ(std::string("abc"), stripcolors(std::string("|15abc")));
}

TEST(StringsTest, StripColors_AnsiSeq) {
  EXPECT_EQ(std::string(""), stripcolors(std::string("\x1b[0m")));
  EXPECT_EQ(std::string(""), stripcolors(std::string("\x1b[0;33;46;1m")));
  EXPECT_EQ(std::string("|"), stripcolors(std::string("|\x1b[0;33;46;1m")));
  EXPECT_EQ(std::string("abc"), stripcolors(std::string("|15\x1b[0;33;46;1mabc")));
  EXPECT_EQ(std::string("abc"),
            stripcolors(std::string("\x1b[0m|15\x1b[0;33;46;1ma\x1b[0mb\x1b[0mc\x1b[0m")));
}

TEST(StringsTest, StringColors_CharStarVersion) {
  EXPECT_STREQ("", stripcolors(""));
  EXPECT_STREQ("|", stripcolors("|"));
  EXPECT_STREQ("|0", stripcolors("|0"));
  EXPECT_STREQ("12345", stripcolors("12345"));
}

TEST(StringsTest, Properize) {
  EXPECT_EQ(std::string("Rushfan"), properize(std::string("rushfan")));
  EXPECT_EQ(std::string("Rushfan"), properize(std::string("rUSHFAN")));
  EXPECT_EQ(std::string(""), properize(std::string("")));
  EXPECT_EQ(std::string(" "), properize(std::string(" ")));
  EXPECT_EQ(std::string("-"), properize(std::string("-")));
  EXPECT_EQ(std::string("."), properize(std::string(".")));
  EXPECT_EQ(std::string("R"), properize(std::string("R")));
  EXPECT_EQ(std::string("R"), properize(std::string("r")));
  EXPECT_EQ(std::string("Ru"), properize(std::string("RU")));
  EXPECT_EQ(std::string("R.U"), properize(std::string("r.u")));
  EXPECT_EQ(std::string("R U"), properize(std::string("r u")));
  EXPECT_EQ(std::string("Rushfan"), properize(std::string("Rushfan")));
}

TEST(StringsTest, StrCat_Smoke) {
  static const std::string kRushfan = "rushfan";
  EXPECT_EQ(kRushfan, StrCat("rush", "fan"));
  EXPECT_EQ(kRushfan, StrCat("ru", "sh", "fan"));
  EXPECT_EQ(kRushfan, StrCat("ru", "sh", "f", "an"));
  EXPECT_EQ(kRushfan, StrCat("r", "u", "sh", "f", "an"));
  EXPECT_EQ(kRushfan, StrCat("r", "u", "s", "h", "f", "an"));
}

TEST(StringsTest, StrCat_AlphaNumeric) {
  static const std::string kWoot = "w00t";
  EXPECT_EQ(kWoot, StrCat("w", 0, 0, "t"));
}

TEST(StringsTest, StringReplace_EntireString) {
  std::string s = "Hello";
  const std::string world = "World";
  StringReplace(&s, "Hello", "World");
  EXPECT_EQ(world, s);
}

TEST(StringsTest, StringReplace_PartialString) {
  std::string s = "Hello World";
  const std::string expected = "World World";
  StringReplace(&s, "Hello", "World");
  EXPECT_EQ(expected, s);
}

TEST(StringsTest, StringReplace_NotFound) {
  std::string s = "Hello World";
  const std::string expected(s);
  StringReplace(&s, "Dude", "Where's my car");
  EXPECT_EQ(expected, s);
}

TEST(StringsTest, SplitString_Basic) {
  const std::string s = "Hello World";
  const std::vector<std::string> expected = {"Hello", "World"};
  std::vector<std::string> actual;
  SplitString(s, " ", &actual);
  EXPECT_EQ(expected, actual);
}

TEST(StringsTest, SplitString_BasicReturned) {
  const std::string s = "Hello World";
  const std::vector<std::string> expected = {"Hello", "World"};
  const auto actual = SplitString(s, " ");
  EXPECT_EQ(expected, actual);
}

TEST(StringsTest, SplitString_ExtraSingleDelim) {
  const std::string s = "Hello   World";
  const std::vector<std::string> expected = {"Hello", "World"};
  std::vector<std::string> actual;
  SplitString(s, " ", &actual);
  EXPECT_EQ(expected, actual);
}

TEST(StringsTest, SplitString_ExtraSingleDelim_NoSkipEmpty) {
  const std::string s = "Hello   World";
  const std::vector<std::string> expected = {"Hello", "", "", "World"};
  std::vector<std::string> actual;
  SplitString(s, " ", false, &actual);
  EXPECT_EQ(expected, actual);
}

TEST(StringsTest, SplitString_TwoDelims) {
  const std::string s = "Hello\tWorld Everyone";
  const std::vector<std::string> expected = {"Hello", "World", "Everyone"};
  std::vector<std::string> actual;
  SplitString(s, " \t", &actual);
  EXPECT_EQ(expected, actual);
}

TEST(StringsTest, SplitString_TwoDelimsBackToBack) {
  const std::string s = "Hello\t\tWorld  \t\t  Everyone";
  const std::vector<std::string> expected = {"Hello", "World", "Everyone"};
  std::vector<std::string> actual;
  SplitString(s, " \t", &actual);
  EXPECT_EQ(expected, actual);
}


TEST(StringsTest, SplitOnce_Smoke) {
  auto [p, s] = SplitOnce("user.name", ".");
  EXPECT_EQ("user", p);
  EXPECT_EQ("name", s);
}

TEST(StringsTest, SplitOnce_Empty) {
  auto [p, s] = SplitOnce("", ".");
  EXPECT_EQ("", p);
  EXPECT_EQ("", s);
}

TEST(StringsTest, SplitOnce_End) {
  auto [p, s] = SplitOnce("user.", ".");
  EXPECT_EQ("user", p);
  EXPECT_EQ("", s);
}

TEST(StringsTest, SplitOnce_Start) {
  auto [p, s] = SplitOnce(".user", ".");
  EXPECT_EQ("", p);
  EXPECT_EQ("user", s);
}

TEST(StringsTest, SplitOnceLast) {
  auto [p, s] = SplitOnceLast("a.b.c", ".");
  EXPECT_EQ("a.b", p);
  EXPECT_EQ("c", s);
  auto [np, ns] = SplitOnceLast("abc", ".");
  EXPECT_EQ("abc", np);
  EXPECT_EQ("", ns);
}

// The SplitString that SplitString's string_view rewrite replaced, kept to
// check that the two agree.
static std::vector<std::string> OldSplitString(const std::string& original_string,
                                               const std::string& delims, bool skip_empty) {
  std::vector<std::string> out;
  auto s(original_string);
  for (auto found = s.find_first_of(delims); found != std::string::npos;
       s = s.substr(found + 1), found = s.find_first_of(delims)) {
    if (found > 0) {
      out.push_back(s.substr(0, found));
    } else if (!skip_empty && found == 0) {
      out.push_back({});
    }
  }
  if (!s.empty()) {
    out.push_back(s);
  }
  return out;
}

TEST(StringsTest, SplitString_MatchesOldImplementation) {
  // Every string of up to 6 characters from {'a', ' ', ','}, split on " ,".
  constexpr std::string_view alphabet = "a ,";
  std::vector<std::string> inputs{""};
  for (size_t begin = 0, len = 0; len < 6; ++len) {
    const auto end = inputs.size();
    for (auto i = begin; i < end; ++i) {
      for (const auto c : alphabet) {
        inputs.push_back(inputs[i] + c);
      }
    }
    begin = end;
  }
  ASSERT_EQ(1093u, inputs.size());
  for (const auto& s : inputs) {
    for (const auto skip_empty : {true, false}) {
      EXPECT_EQ(OldSplitString(s, " ,", skip_empty), SplitString(s, " ,", skip_empty))
          << "input: '" << s << "' skip_empty: " << skip_empty;
    }
  }
}

TEST(StringsTest, JoinStrings) {
  EXPECT_EQ("", JoinStrings({}, "\n"));
  EXPECT_EQ("a\n", JoinStrings({"a"}, "\n"));
  // end_of_line goes after every line, including the last.
  EXPECT_EQ("a\r\nb\r\n", JoinStrings({"a", "b"}, "\r\n"));
  EXPECT_EQ("ab", JoinStrings({"a", "b"}, ""));
}

TEST(StringsTest, String_int16_t) {
  EXPECT_EQ(1234, to_number<int16_t>("1234"));
  EXPECT_EQ(0, to_number<int16_t>("0"));
  EXPECT_EQ(-1234, to_number<int16_t>("-1234"));

  EXPECT_EQ(std::numeric_limits<int16_t>::max(), to_number<int16_t>("999999"));
  EXPECT_EQ(std::numeric_limits<int16_t>::min(), to_number<int16_t>("-999999"));

  EXPECT_EQ(0, to_number<int16_t>(""));
  EXPECT_EQ(0, to_number<int16_t>("ASDF"));
}

TEST(StringsTest, String_uint16_t) {
  EXPECT_EQ(1234, to_number<uint16_t>("1234"));
  EXPECT_EQ(0, to_number<uint16_t>("0"));

  EXPECT_EQ(std::numeric_limits<uint16_t>::max(), to_number<uint16_t>("999999"));

  EXPECT_EQ(0, to_number<uint16_t>(""));
  EXPECT_EQ(0, to_number<uint16_t>("ASDF"));
}

TEST(StringsTest, String_unsigned_int) {
  EXPECT_EQ(1234u, to_number<unsigned int>("1234"));
  EXPECT_EQ(static_cast<unsigned int>(0), to_number<unsigned int>("0"));

  EXPECT_EQ(999999u, to_number<unsigned int>("999999"));

  EXPECT_EQ(0u, to_number<unsigned int>(""));
  EXPECT_EQ(0u, to_number<unsigned int>("ASDF"));
}

TEST(StringsTest, String_int) {
  EXPECT_EQ(1234, to_number<int>("1234"));
  EXPECT_EQ(0, to_number<int>("0"));

  EXPECT_EQ(999999, to_number<int>("999999"));
  EXPECT_EQ(-999999, to_number<int>("-999999"));

  EXPECT_EQ(0, to_number<int>(""));
  EXPECT_EQ(0, to_number<int>("ASDF"));
}

TEST(StringsTest, String_int8_t) {
  EXPECT_EQ(std::numeric_limits<int8_t>::max(), to_number<int8_t>("1234"));
  EXPECT_EQ(0, to_number<int8_t>("0"));
  EXPECT_EQ(std::numeric_limits<int8_t>::min(), to_number<int8_t>("-1234"));

  EXPECT_EQ(std::numeric_limits<int8_t>::max(), to_number<int8_t>("999999"));
  EXPECT_EQ(std::numeric_limits<int8_t>::min(), to_number<int8_t>("-999999"));

  EXPECT_EQ(0, to_number<int8_t>(""));
  EXPECT_EQ(0, to_number<int8_t>("ASDF"));
}

TEST(StringsTest, String_uint8_t) {
  EXPECT_EQ(12, to_number<uint8_t>("12"));
  EXPECT_EQ(255, to_number<uint8_t>("255"));
  EXPECT_EQ(0, to_number<uint8_t>("0"));

  EXPECT_EQ(std::numeric_limits<uint8_t>::max(), to_number<uint8_t>("999999"));

  EXPECT_EQ(0, to_number<uint8_t>(""));
  EXPECT_EQ(0, to_number<uint8_t>("ASDF"));
}


TEST(StringsTest, StringJustify_Left) {
  std::string a("a");
  StringJustify(&a, 2, ' ', JustificationType::LEFT);
  EXPECT_EQ("a ", a);

  std::string b("b");
  StringJustify(&b, 2, ' ', JustificationType::LEFT);
  EXPECT_EQ("b ", b);
}

TEST(StringsTest, StringJustify_LeftOtherChar) {
  std::string a("a");
  StringJustify(&a, 2, '.', JustificationType::LEFT);
  EXPECT_EQ("a.", a);

  std::string b("b");
  StringJustify(&b, 2, '.', JustificationType::LEFT);
  EXPECT_EQ("b.", b);
}

TEST(StringsTest, StringJustify_Right) {
  std::string a("a");
  StringJustify(&a, 2, ' ', JustificationType::RIGHT);
  EXPECT_EQ(" a", a);

  std::string b("b");
  StringJustify(&b, 2, ' ', JustificationType::RIGHT);
  EXPECT_EQ(" b", b);
}

TEST(StringsTest, StringJustify_RightOtherChar) {
  std::string a("a");
  StringJustify(&a, 2, '.', JustificationType::RIGHT);
  EXPECT_EQ(".a", a);

  std::string b("b");
  StringJustify(&b, 2, '.', JustificationType::RIGHT);
  EXPECT_EQ(".b", b);
}

TEST(StringsTest, StringJustify_LongerString) {
  std::string a("aaa");
  StringJustify(&a, 2, ' ', JustificationType::LEFT);
  EXPECT_EQ("aa", a);

  std::string b("bbb");
  StringJustify(&b, 2, ' ', JustificationType::RIGHT);
  EXPECT_EQ("bb", b);
}

TEST(StringsTest, StringTrim) {
  std::string a = " a ";
  StringTrim(&a);
  EXPECT_EQ("a", a);

  std::string b = "b";
  StringTrim(&b);
  EXPECT_EQ("b", b);
}

TEST(StringsTest, StringTrimBegin) {
  std::string a = " a ";
  StringTrimBegin(&a);
  EXPECT_EQ("a ", a);
}

TEST(StringsTest, StringTrimEnd) {
  std::string a = " a ";
  StringTrimEnd(&a);
  EXPECT_EQ(" a", a);
}

TEST(StringsTest, StringTrimEnd_NoTrailingSpace) {
  std::string a = " a";
  StringTrimEnd(&a);
  EXPECT_EQ(" a", a);
}

TEST(StringsTest, StringTrimEnd_Empty) {
  std::string a;
  StringTrimEnd(&a);
  EXPECT_TRUE(a.empty());
}

TEST(StringsTest, StringTrimEnd_StringView) {
  const auto a = StringTrimEnd(" a ");
  EXPECT_EQ(" a", a);
}

TEST(StringsTest, StringTrimEnd_StringView_Empty) {
  const auto a = StringTrimEnd("");
  EXPECT_TRUE(a.empty());
}

TEST(StringsTest, StringUpperCase) {
  std::string a = "aB";
  StringUpperCase(&a);
  EXPECT_EQ("AB", a);
}

TEST(StringsTest, StringLowerCase) {
  std::string a = "aB";
  StringLowerCase(&a);
  EXPECT_EQ("ab", a);
}

// Bytes above 0x7F (CP437 text) are left alone, not passed to toupper as
// negative values.
TEST(StringsTest, StringUpperLowerCase_HighBytes) {
  const std::string high = "a\x80\x8e\xe9\xffZ";
  EXPECT_EQ("A\x80\x8e\xe9\xffZ", ToStringUpperCase(high));
  EXPECT_EQ("a\x80\x8e\xe9\xffz", ToStringLowerCase(high));
}

TEST(StringsTest, IEQuals_charstar) {
  EXPECT_TRUE(iequals("foo", "foo"));
  EXPECT_FALSE(iequals("foo", "fo"));
  EXPECT_FALSE(iequals("fo", "foo"));
  EXPECT_FALSE(iequals("", "foo"));
  EXPECT_FALSE(iequals("foo", ""));
}

TEST(StringsTest, IEQuals) {
  EXPECT_TRUE(iequals(std::string("foo"), std::string("foo")));
  EXPECT_FALSE(iequals(std::string("foo"), std::string("fo")));
  EXPECT_FALSE(iequals(std::string("fo"), std::string("foo")));
  EXPECT_FALSE(iequals(std::string(""), std::string("foo")));
  EXPECT_FALSE(iequals(std::string("foo"), std::string("")));
}

TEST(StringsTest, WordWrap) {
  EXPECT_TRUE(WordWrap("", 10).empty());
  EXPECT_TRUE(WordWrap("   ", 10).empty());
  EXPECT_EQ(std::vector<std::string>({"abc def"}), WordWrap("abc def", 7));
  EXPECT_EQ(std::vector<std::string>({"abc", "def"}), WordWrap("abc def", 6));
  EXPECT_EQ(std::vector<std::string>({"abc", "def", "g"}), WordWrap("abc  def g", 3));
  // A word that is longer than the width is not broken.
  EXPECT_EQ(std::vector<std::string>({"ab", "abcdefgh", "cd"}), WordWrap("ab abcdefgh cd", 5));
}

TEST(StringsTest, SizeWithoutColors) {
  EXPECT_EQ(1, size_without_colors("a"));
  EXPECT_EQ(1, size_without_colors("|#1a"));
  EXPECT_EQ(1, size_without_colors("|09a"));
  EXPECT_EQ(1, size_without_colors("|17|10a"));
}

TEST(StringsTest, SizeWithoutColors_AnsiStr) {
  EXPECT_EQ(0, size_without_colors("\x1b[0m"));
  EXPECT_EQ(0, size_without_colors("\x1b[0;33;46;1m"));
  EXPECT_EQ(1, size_without_colors("|\x1b[0;33;46;1m"));
  EXPECT_EQ(3, size_without_colors("|15\x1b[0;33;46;1mabc"));
  EXPECT_EQ(3, size_without_colors("\x1b[0m|15\x1b[0;33;46;1ma\x1b[0mb\x1b[0mc\x1b[0m"));
}

TEST(StringsTest, TrimToSizeIgnoreColors) {
  EXPECT_EQ("a", trim_to_size_ignore_colors("a", 1));
  EXPECT_EQ("|#5a", trim_to_size_ignore_colors("|#5a", 1));
  EXPECT_EQ("|09|16a", trim_to_size_ignore_colors("|09|16a", 1));
  EXPECT_EQ("|09|16a|09", trim_to_size_ignore_colors("|09|16a|09", 1));
  EXPECT_EQ("|09|16a", trim_to_size_ignore_colors("|09|16aa|09", 1));
}

TEST(StringsTest, Test_Compiler_Supports_PutTime) {
  using std::chrono::system_clock;

  auto t = system_clock::to_time_t(system_clock::now());
  auto tm = *std::localtime(&t);
  std::ostringstream ss;
  ss << std::put_time(&tm, "%Z");
  const auto s = ss.str();

  ASSERT_FALSE(s.empty());
}

TEST(StringsTest, Size) {
  EXPECT_EQ(3u, wwiv::strings::size("Yo!"));
  EXPECT_EQ(0u, wwiv::strings::size(""));
  const std::string yo = "Yo!";
  EXPECT_EQ(3u, wwiv::strings::size(yo));
  EXPECT_EQ(0u, wwiv::strings::size(std::string("")));
}

TEST(StringsTest, SSize) {
  EXPECT_EQ(3, wwiv::strings::ssize("Yo!"));
  EXPECT_EQ(0, wwiv::strings::ssize(""));
  const std::string yo = "Yo!";
  EXPECT_EQ(3, wwiv::strings::ssize(yo));
  EXPECT_EQ(0, wwiv::strings::ssize(std::string("")));
}

TEST(StringsTest, ToNumber_IgnoresStaleErrno) {
  // A leftover ERANGE from an unrelated call used to make a valid number 0.
  errno = ERANGE;
  EXPECT_EQ(42, to_number<int>("42"));
  errno = ERANGE;
  EXPECT_EQ(42u, to_number<unsigned int>("42"));
}

TEST(StringsTest, ToNumber_Int64) {
  // long is 32 bits on Windows, so these used to be truncated there.
  EXPECT_EQ(9'000'000'000LL, to_number<int64_t>("9000000000"));
  EXPECT_EQ(-9'000'000'000LL, to_number<int64_t>("-9000000000"));
  EXPECT_EQ(9'000'000'000ULL, to_number<uint64_t>("9000000000"));
}

TEST(StringsTest, ToNumber_Unsigned_Negative) {
  // strtoul negates "-1" to ULONG_MAX, which used to saturate to the maximum.
  EXPECT_EQ(0, to_number<uint16_t>("-1"));
  EXPECT_EQ(0u, to_number<uint32_t>(" -5"));
  EXPECT_EQ(0u, to_number<unsigned int>("-0"));
}

TEST(StringsTest, ToNumber_Saturates) {
  // Values too big for long used to come back as 0 instead of saturating.
  EXPECT_EQ(std::numeric_limits<int>::max(), to_number<int>("99999999999999999999999"));
  EXPECT_EQ(std::numeric_limits<int>::min(), to_number<int>("-99999999999999999999999"));
  EXPECT_EQ(std::numeric_limits<uint64_t>::max(), to_number<uint64_t>("99999999999999999999999"));
  EXPECT_EQ(std::numeric_limits<int8_t>::max(), to_number<int8_t>("1000"));
  EXPECT_EQ(std::numeric_limits<int8_t>::min(), to_number<int8_t>("-1000"));
}

TEST(StringsTest, ToNumber_ParsesLeadingNumber) {
  // date_to_daten relies on this to read the month from "MM/DD/YY".
  EXPECT_EQ(12, to_number<int>("12/25/99"));
  EXPECT_EQ(42, to_number<int>("  42abc"));
  EXPECT_EQ(42, to_number<int>("+42"));
  EXPECT_EQ(0, to_number<int>("abc42"));
  EXPECT_EQ(255, to_number<int>("ff", 16));
  EXPECT_EQ(255u, to_number<unsigned int>("0xff", 16));
}

#ifndef _WIN32
TEST(StringsTest, StrRev) {
  // strrev used to copy from an uninitialized buffer into its argument.
  char s[] = "abc";
  EXPECT_STREQ("cba", strrev(s));
  char one[] = "a";
  EXPECT_STREQ("a", strrev(one));
  char empty[] = "";
  EXPECT_STREQ("", strrev(empty));
}
#endif

TEST(StringsTest, StripColors_CharPtr_Long) {
  // The char* overload used to copy into a static char[255].
  const std::string s(1000, 'x');
  const auto in = "|15" + s;
  EXPECT_EQ(s, std::string(stripcolors(in.c_str())));
}

// The <cctype> functions need an unsigned char value. CP437 bytes above 0x7F
// are negative as char, which is undefined behaviour and asserts in MSVC's
// debug CRT.
TEST(StringsTest, IEquals_HighBit) {
  EXPECT_TRUE(iequals(std::string("\xE9t\xE9"), std::string("\xE9T\xE9")));
  EXPECT_FALSE(iequals(std::string("\xE9"), std::string("\xEA")));
}

TEST(StringsTest, IFindFirst_HighBit) {
  EXPECT_TRUE(ifind_first("caf\xE9 au lait", "AU"));
  EXPECT_TRUE(ifind_first("caf\xE9", "\xE9"));
  EXPECT_FALSE(ifind_first("caf\xE9", "\xEA"));
}

TEST(StringsTest, StripColors_HighBit) {
  EXPECT_EQ(std::string("|1\xE9"), stripcolors(std::string("|1\xE9")));
  EXPECT_EQ(std::string("\x03\xE9"), stripcolors(std::string("\x03\xE9")));
  EXPECT_EQ(std::string("\xE9"), stripcolors(std::string("\x1b[1m\xE9")));
}

TEST(StringsTest, ChangeCase_HighBit) {
  EXPECT_EQ('A', to_upper_case<char>('a'));
  EXPECT_EQ('a', to_lower_case<char>('A'));
  EXPECT_EQ('\xE9', to_upper_case<char>('\xE9'));
  EXPECT_EQ('\xE9', to_lower_case<char>('\xE9'));
  EXPECT_EQ(0xE9, to_upper_case<unsigned char>(0xE9));
  EXPECT_EQ('A', to_upper_case_char('a'));
}

TEST(StringsTest, ChangeCase_Int) {
  EXPECT_EQ('A', to_upper_case<int>('a'));
  // A char converted to int keeps its sign.
  EXPECT_EQ(static_cast<int>('\xE9'), to_upper_case<int>('\xE9'));
  EXPECT_EQ(0xE9, to_upper_case<int>(0xE9));
  // Values that aren't characters, like key codes, are returned unchanged.
  EXPECT_EQ(0x1234, to_upper_case<int>(0x1234));
  EXPECT_EQ(-1000, to_lower_case<int>(-1000));
}

TEST(StringsTest, Properize_HighBit) {
  EXPECT_EQ("Caf\xE9 Au Lait", properize(std::string("CAF\xE9 AU LAIT")));
}

TEST(StringsTest, StrCat_Types) {
  EXPECT_EQ("a1c2.5xy-31A", StrCat("a", 1, 'c', 2.5, std::string("x"), std::string_view("y"), -3,
                                   1u, static_cast<int8_t>(65)));
  EXPECT_EQ("", StrCat());
  EXPECT_EQ("", StrCat(""));
}

TEST(StringsTest, StrCat_Manipulators) {
  // One stream for all of the arguments, so manipulators carry over to the
  // arguments after them, as with operator<<.
  EXPECT_EQ("ff 10", StrCat(std::hex, 255, " ", 16));
  EXPECT_EQ("   7|", StrCat(std::setw(4), 7, "|"));
}

TEST(StringsTest, ToCharArray) {
  char a[5];
  EXPECT_TRUE(to_char_array(a, "abc"));
  EXPECT_EQ(0, memcmp(a, "abc\0\0", 5));
  EXPECT_TRUE(to_char_array(a, std::string("abcd")));
  EXPECT_EQ(0, memcmp(a, "abcd\0", 5));
  EXPECT_TRUE(to_char_array(a, ""));
  EXPECT_EQ(0, memcmp(a, "\0\0\0\0\0", 5));
}

TEST(StringsTest, ToCharArray_Truncates) {
  char a[5];
  // Exactly SIZE characters doesn't fit: the last one makes way for the '\0'.
  EXPECT_FALSE(to_char_array(a, "abcde"));
  EXPECT_EQ(0, memcmp(a, "abcd\0", 5));
  EXPECT_FALSE(to_char_array(a, std::string(100, 'x')));
  EXPECT_EQ(0, memcmp(a, "xxxx\0", 5));
}

TEST(StringsTest, ToCharArray_ClearsStaleBytes) {
  char a[5];
  memset(a, 'x', sizeof(a));
  EXPECT_TRUE(to_char_array(a, "ab"));
  EXPECT_EQ(0, memcmp(a, "ab\0\0\0", 5));
}

TEST(StringsTest, ToCharArrayTrim) {
  char a[5];
  EXPECT_TRUE(to_char_array_trim(a, "abc"));
  EXPECT_EQ(0, memcmp(a, "abc\0\0", 5));
  EXPECT_FALSE(to_char_array_trim(a, "abcdef"));
  EXPECT_EQ(0, memcmp(a, "abcd\0", 5));
}

TEST(StringsTest, ToCharArrayNoNull) {
  char a[5];
  memset(a, 'x', sizeof(a));
  EXPECT_TRUE(to_char_array_no_null(a, "ab"));
  EXPECT_EQ(0, memcmp(a, "ab\0\0\0", 5));
  EXPECT_TRUE(to_char_array_no_null(a, "abcde"));
  EXPECT_EQ(0, memcmp(a, "abcde", 5));
  EXPECT_FALSE(to_char_array_no_null(a, "abcdef"));
  EXPECT_EQ(0, memcmp(a, "abcde", 5));
}

TEST(StringsTest, ToCharArray_StopsAtEmbeddedNul) {
  // Like strncpy: nothing after the first '\0' is copied.
  const std::string s("ab\0XYZ", 6);
  char a[8];
  memset(a, 'x', sizeof(a));
  EXPECT_TRUE(to_char_array(a, s));
  EXPECT_EQ(0, memcmp(a, "ab\0\0\0\0\0\0", 8));
  char b[5];
  memset(b, 'x', sizeof(b));
  EXPECT_TRUE(to_char_array_no_null(b, s));
  EXPECT_EQ(0, memcmp(b, "ab\0\0\0", 5));
}

TEST(StringsTest, FromCharArray) {
  const char full[5] = {'a', 'b', 'c', 'd', 'e'};
  EXPECT_EQ("abcde", from_char_array(full));
  const char part[5] = {'a', 'b', '\0', 'x', 'x'};
  EXPECT_EQ("ab", from_char_array(part));
  const char empty[5] = {};
  EXPECT_EQ("", from_char_array(empty));
}

TEST(StringsTest, ToCharArray_FromCharArray_RoundTrip) {
  char a[8];
  to_char_array(a, "hello");
  EXPECT_EQ("hello", from_char_array(a));
  to_char_array_no_null(a, "12345678");
  EXPECT_EQ("12345678", from_char_array(a));
}

TEST(StringsTest, ParseNumber) {
  EXPECT_EQ(42, parse_number<int>("42"));
  EXPECT_EQ(-42, parse_number<int>("-42"));
  EXPECT_EQ(0, parse_number<int>("0"));
  EXPECT_EQ(255, parse_number<uint8_t>("255"));
  EXPECT_EQ(255, parse_number<int>("ff", 16));
  EXPECT_EQ(9'000'000'000LL, parse_number<int64_t>("9000000000"));
}

TEST(StringsTest, ParseNumber_Rejects) {
  EXPECT_EQ(std::nullopt, parse_number<int>(""));
  EXPECT_EQ(std::nullopt, parse_number<int>("abc"));
  EXPECT_EQ(std::nullopt, parse_number<int>(" 42"));
  EXPECT_EQ(std::nullopt, parse_number<int>("42 "));
  EXPECT_EQ(std::nullopt, parse_number<int>("+42"));
  EXPECT_EQ(std::nullopt, parse_number<int>("12/25/99"));
  EXPECT_EQ(std::nullopt, parse_number<int>("1.5"));
  EXPECT_EQ(std::nullopt, parse_number<unsigned int>("-1"));
  EXPECT_EQ(std::nullopt, parse_number<uint8_t>("256"));
  EXPECT_EQ(std::nullopt, parse_number<int8_t>("-129"));
  EXPECT_EQ(std::nullopt, parse_number<int>("99999999999999999999"));
  EXPECT_EQ(std::nullopt, parse_number<int>("10", 0));
  EXPECT_EQ(std::nullopt, parse_number<int>("10", 1));
  EXPECT_EQ(std::nullopt, parse_number<int>("10", 37));
}

TEST(StringsTest, ICompare) {
  EXPECT_EQ(0, icompare("abc", "ABC"));
  EXPECT_EQ(0, icompare("", ""));
  EXPECT_LT(icompare("abc", "ABD"), 0);
  EXPECT_GT(icompare("ABD", "abc"), 0);
  // A prefix sorts first.
  EXPECT_LT(icompare("ab", "ABC"), 0);
  EXPECT_GT(icompare("abc", "AB"), 0);
  // Letters compare as lower case, as strcasecmp does: '_' (0x5f) is after
  // 'Z' (0x5a) but before 'z' (0x7a).
  EXPECT_LT(icompare("_", "Z"), 0);
  // High-bit characters don't go negative.
  EXPECT_GT(icompare("\xe9", "a"), 0);
}

TEST(StringsTest, ICompare_StringViews) {
  const std::string s = "Hello World";
  EXPECT_EQ(0, icompare(std::string_view(s).substr(0, 5), "HELLO"));
}

TEST(StringsTest, IStartsWith) {
  EXPECT_TRUE(istarts_with("Re: hello", "re:"));
  EXPECT_TRUE(istarts_with("RE:", "re:"));
  EXPECT_TRUE(istarts_with("anything", ""));
  EXPECT_FALSE(istarts_with("re", "re:"));
  EXPECT_FALSE(istarts_with("hello", "re:"));
  char blt[101] = "blt-1234.txt";
  EXPECT_TRUE(istarts_with(blt, "BLT-"));
}

TEST(StringsTest, IEquals_StringView) {
  const std::string s = "Hello";
  EXPECT_TRUE(iequals(s, "HELLO"));
  EXPECT_TRUE(iequals(std::string_view("HELLO world").substr(0, 5), s));
  EXPECT_FALSE(iequals(s, "HELLO!"));
}

TEST(StringsTest, StringReplace_EmptyOld) {
  // An empty old_string would match at every position, so it's ignored.
  std::string s = "abc";
  StringReplace(&s, "", "x");
  EXPECT_EQ("abc", s);
}

TEST(StringsTest, StringTrim_View) {
  // Not plain literals: GCC lets those convert to char*, which picks the
  // in-place StringTrim(char*).
  EXPECT_EQ("a b", StringTrim(std::string_view("  a b \t\r\n")));
  EXPECT_EQ("", StringTrim(std::string_view(" \t ")));
  EXPECT_EQ("", StringTrim(std::string_view{}));
  const char* p = " x ";
  EXPECT_EQ("x", StringTrim(p));
}

TEST(StringsTest, ToNumber_Float) {
  EXPECT_FLOAT_EQ(1.5f, to_number<float>("1.50"));
  EXPECT_FLOAT_EQ(0.01f, to_number<float>("0.01"));
  EXPECT_FLOAT_EQ(0.1f, to_number<float>(" .10 3=0.00"));
  EXPECT_FLOAT_EQ(-2.0f, to_number<float>("-2"));
  EXPECT_EQ(0.0f, to_number<float>("0.00"));
  EXPECT_EQ(0.0f, to_number<float>(""));
  EXPECT_EQ(0.0f, to_number<float>("abc"));
  EXPECT_DOUBLE_EQ(3.25, to_number<double>("3.25"));
}
