/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)1998-2022, WWIV Software Services             */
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
#ifndef INCLUDED_CORE_STRINGS_H
#define INCLUDED_CORE_STRINGS_H

// ReSharper disable once CppUnusedIncludeDirective
#include <algorithm>
#include <charconv>
#include <concepts>
#include <cstdlib> // strtoll, strtoull
#include <cstring>
// ReSharper disable once CppUnusedIncludeDirective
#include <ctime>   // struct tm
#include <functional>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// NOTE(rushfan): Keep all of these since sometimes windows headers get
// included before this one.
#ifdef StrCat
#undef StrCat
#endif // StrCat
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif


namespace wwiv::strings {

enum class JustificationType { LEFT, RIGHT };

/**
 * Concatenates the arguments, formatting each one with operator<<.
 *
 * All arguments go through one stream, so a manipulator such as std::hex
 * applies to the arguments after it, as it would with operator<<.
 */
template <typename... Args> std::string StrCat(const Args&... args) noexcept {
  try {
    std::ostringstream ss;
    (ss << ... << args);
    return ss.str();
  } catch (...) {
    return {};
  }
}

  /**
   * Copies s into the fixed-size array out, truncating it to SIZE - 1
   * characters, and fills the rest of out with '\0' (like strncpy), so the
   * array is always null-terminated and records written to disk hold no stale
   * bytes. Behaves the same on every platform. Like strncpy, s ends at its
   * first '\0', if it has one.
   *
   * Returns true if all of s fit, false if it was truncated.
   */
  template <size_t SIZE> bool to_char_array(char (&out)[SIZE], std::string_view s) noexcept {
    static_assert(SIZE > 0);
    s = s.substr(0, s.find('\0'));
    const auto n = s.copy(out, SIZE - 1);
    std::fill(out + n, out + SIZE, '\0');
    return s.size() < SIZE;
  }

  /**
   * Copies s into a fixed-width field of SIZE characters, truncating it to
   * SIZE characters, and fills the rest with '\0'.
   * ** NB: ** If s has SIZE or more characters, out is not null-terminated.
   * Like strncpy, s ends at its first '\0', if it has one.
   *
   * Returns true if all of s fit, false if it was truncated.
   */
  template <size_t SIZE> bool to_char_array_no_null(char (&out)[SIZE], std::string_view s) noexcept {
    s = s.substr(0, s.find('\0'));
    const auto n = s.copy(out, SIZE);
    std::fill(out + n, out + SIZE, '\0');
    return s.size() <= SIZE;
  }

  /** Same as to_char_array. */
  template <size_t SIZE> bool to_char_array_trim(char (&out)[SIZE], std::string_view s) noexcept {
    return to_char_array(out, s);
  }

  /**
   * The text in a fixed-size char array: up to its first '\0', or all SIZE
   * characters if there is none. Use this rather than std::string(in), which
   * reads past the end of the array when the field is full.
   */
  template <size_t SIZE>
  [[nodiscard]] std::string_view from_char_array(const char (&in)[SIZE]) noexcept {
    return {in, static_cast<size_t>(std::find(in, in + SIZE, '\0') - in)};
  }

  // Comparisons
  [[nodiscard]] bool IsEquals(const char* str1, const char* str2);
  [[nodiscard]] bool iequals(const char* str1, const char* str2);
  [[nodiscard]] bool iequals(std::string_view s1, std::string_view s2) noexcept;
  [[nodiscard]] int StringCompareIgnoreCase(const char* str1, const char* str2);

  /**
   * Compares a and b ignoring ASCII case, like strcasecmp: returns a negative
   * number, 0 or a positive number. Embedded '\0' characters are compared
   * like any other.
   */
  [[nodiscard]] int icompare(std::string_view a, std::string_view b) noexcept;

  /** Returns true if s starts with prefix, ignoring case. */
  [[nodiscard]] bool istarts_with(std::string_view s, std::string_view prefix) noexcept;
  [[nodiscard]] int StringCompare(const char* str1, const char* str2);

  /**
   * @brief Replace all occurences in `orig` of `old_string` with `new_string`.
   * @param[in,out] orig original string containing the text to which to apply substitutions
   * @param[in]     old_string    substrings to be replaced by new_string
   * @param[in]     new_string    substrings to replace old_string
   * Does nothing if old_string is empty.
  */
  void StringReplace(std::string* orig, const std::string& old_string,
                     const std::string& new_string);

  /**
   * @brief Splits a string on the boundaries defined by delims 
   * 
   * @param[in] original_string The string to be split
   * @param[in] delims          the boundaries at which to split the strong
   * @return                    A vector containing original_string split at delims
  */
  std::vector<std::string> SplitString(std::string_view original_string,
                                       std::string_view delims);

  /**
   * @brief Splits a string on the boundaries defined by delims
   * 
   * @param[in] original_string The string to be split
   * @param[in] delims          the boundaries at which to split the strong
   * @param[in[ skip_empty      Should empty strings be not included in the returned std::vector.
   * @return                    A vector containing original_string split at delims
   */
  [[nodiscard]] std::vector<std::string> SplitString(std::string_view original_string,
                                       std::string_view delims, bool skip_empty);

  /**
   * @brief Splits a string on the boundaries defined by delims
   * 
   * @param[in] original_string The string to be split
   * @param[in] delims          the boundaries at which to split the strong
   * @param[out] out            A vector containing original_string split at delims
   */
  void SplitString(std::string_view original_string, std::string_view delims,
                   std::vector<std::string>* out);

  /**
   * @brief Splits a string on the boundaries defined by delims
   * 
   * @param[in] original_string The string to be split
   * @param[in] delims          the boundaries at which to split the strong
   * @param[in[ skip_empty      Should empty strings be not included in the returned std::vector.
   * @param[out] out            A vector containing original_string split at delims
   */
  void SplitString(std::string_view original_string, std::string_view delims, bool skip_empty,
                   std::vector<std::string>* out);

  /**
   * Splits a string once on the first occurrence of any character in delims.
   */
  std::pair<std::string, std::string> SplitOnce(std::string_view original_string, std::string_view delims);

  /**
   * Splits a string once on the last occurrence of any character in delims.
   */
  std::pair<std::string, std::string> SplitOnceLast(std::string_view original_string, std::string_view delims);

  void StringJustify(std::string* s, int length, char bg,
                     JustificationType just_type);
  void StringTrim(char* str);
  void StringTrim(std::string* s);
  [[nodiscard]] std::string StringTrim(std::string_view orig);

  void StringTrimCRLF(std::string* s);

  /**
   * Removes the whitespace from the end of the string
   * 
   * @param str The string from which to remove the trailing whitespace
   */
  void StringTrimEnd(std::string* s);
  std::string StringTrimEnd(std::string_view s);

  void StringTrimBegin(std::string* s);
  void StringUpperCase(std::string* s);
  [[nodiscard]] std::string ToStringUpperCase(std::string_view s);
  void StringLowerCase(std::string* s);
  [[nodiscard]] std::string ToStringLowerCase(std::string_view s);

  /**
   * Joints the strings in lines, using end_of_line in between each line.
   */
  [[nodiscard]] std::string JoinStrings(const std::vector<std::string>& lines, std::string_view end_of_line);

  /**
   * Splits text into lines of at most width characters, breaking only at
   * spaces. A single word longer than width is kept whole on its own line.
   * The text must not contain color codes. Returns no lines for empty text.
   */
  [[nodiscard]] std::vector<std::string> WordWrap(const std::string& text, int width);

  // String length without colors
  [[nodiscard]] int size_without_colors(const std::string& s);

  /** returns a copy of orig trimmed to size, excluding colors. */
  [[nodiscard]] std::string trim_to_size_ignore_colors(const std::string& orig, int size);

  /**
   * Returns orig padded to size, excluding color codes.
   */
  [[nodiscard]] std::string pad_to_ignore_colors(const std::string& orig, int size);

  // String length
  [[nodiscard]] std::string::size_type size(const std::string& s);

  // String length
  [[nodiscard]] std::string::size_type size(const char* s);

  // String length as an int
  [[nodiscard]] int ssize(const char* s);

  // String length as an int
  [[nodiscard]] int ssize(const unsigned char* s);

  // String length as an int
  [[nodiscard]] int ssize(const std::string& s);

  // String length as an int
  [[nodiscard]] int size_int(const char* s);

  // String length as an int
  [[nodiscard]] int size_int(const unsigned char* s);

  // String length as an int
  [[nodiscard]] int size_int(const std::string& s);

  /** returns a copy of orig trimmed to size, excluding colors. */
  std::string trim_to_size(const std::string& orig, int size);

  namespace internal {
  /**
   * toupper/tolower for a character held in T.
   *
   * The <cctype> functions take an unsigned char value (or EOF), but char is
   * signed on most platforms, so a CP437 byte above 0x7F would be passed as a
   * negative number: undefined behaviour, and an assertion in MSVC's debug CRT.
   * The result keeps the caller's signedness, and a value that isn't a
   * character (such as a key code above 0xFF) is returned unchanged.
   */
  template <bool Upper, class T> T change_case(const T a) {
    auto f = [](unsigned char c) { return Upper ? ::toupper(c) : ::tolower(c); };
    if constexpr (sizeof(T) == 1) {
      return static_cast<T>(f(static_cast<unsigned char>(a)));
    } else {
      if constexpr (std::is_signed_v<T>) {
        if (a < 0) {
          if (a < std::numeric_limits<signed char>::min()) {
            return a;
          }
          return static_cast<T>(static_cast<signed char>(f(static_cast<unsigned char>(a))));
        }
      }
      if (a > std::numeric_limits<unsigned char>::max()) {
        return a;
      }
      return static_cast<T>(f(static_cast<unsigned char>(a)));
    }
  }
  } // namespace internal

  /** Type-safe version of toupper */
  template <std::convertible_to<char> T>
  T to_upper_case(const T a) { return internal::change_case<true>(a); }

  template <std::convertible_to<char> T>
  char to_upper_case_char(const T a) { return static_cast<char>(internal::change_case<true>(a)); }

  /** Type safe version of toupper */
  template <std::convertible_to<char> T>
  T to_lower_case(const T a) { return internal::change_case<false>(a); }

  template <std::convertible_to<char> T>
  char to_lower_case_char(const T a) { return static_cast<char>(internal::change_case<false>(a)); }

  /**
   * Converts the number at the start of s to T, like strtoul: leading
   * whitespace is skipped and anything after the number is ignored, so
   * "12/25/99" is 12. Returns 0 if s doesn't start with a number. Values out of
   * T's range, including any negative number, saturate at T's limits.
   */
  template <std::unsigned_integral T>
  T to_number(const std::string& s, int b = 10) {
    // strtoull accepts a minus sign and negates the result, so "-1" would
    // come back as the largest value.
    if (const auto start = s.find_first_not_of(" \t\n\v\f\r");
        start != std::string::npos && s[start] == '-') {
      return std::numeric_limits<T>::min();
    }
    // On overflow strtoull returns ULLONG_MAX, which saturates below; errno
    // isn't needed (and isn't reset by strtoull when it succeeds).
    const auto result = std::strtoull(s.c_str(), nullptr, b);
    if (result > std::numeric_limits<T>::max()) {
      return std::numeric_limits<T>::max();
    }
    return static_cast<T>(result);
  }

  /**
   * Converts the number at the start of s to T, like strtol: leading
   * whitespace is skipped and anything after the number is ignored, so
   * "12/25/99" is 12. Returns 0 if s doesn't start with a number. Values out of
   * T's range saturate at T's limits.
   */
  template <std::signed_integral T>
  T to_number(const std::string& s, int b = 10) {
    // strtoll, not strtol: long is 32 bits on Windows. On overflow it returns
    // LLONG_MIN or LLONG_MAX, which saturate below.
    const auto result = std::strtoll(s.c_str(), nullptr, b);
    if (result > std::numeric_limits<T>::max()) {
      return std::numeric_limits<T>::max();
    }
    if (result < std::numeric_limits<T>::min()) {
      return std::numeric_limits<T>::min();
    }
    return static_cast<T>(result);
  }

  /**
   * Converts the decimal number at the start of s to T: leading whitespace is
   * skipped and anything after the number is ignored. The decimal point is
   * always '.', whatever the locale. Returns 0 if s doesn't start with a
   * number, or its value is out of T's range.
   */
  template <std::floating_point T>
  T to_number(const std::string& s) {
    const auto start = s.find_first_not_of(" \t\n\v\f\r");
    if (start == std::string::npos) {
      return 0;
    }
    T result{0};
    std::from_chars(s.data() + start, s.data() + s.size(), result);
    return result;
  }

  /**
   * Converts all of s to T, strictly: s must be just a number in base b, with
   * a leading '-' allowed for signed types. Leading or trailing whitespace, a
   * '+' sign or any other characters make it invalid. Returns std::nullopt if
   * s isn't a valid number, the value doesn't fit in T, or b isn't 2 to 36.
   *
   * Use this rather than to_number when bad input should be rejected instead
   * of read as 0 or a prefix.
   */
  template <typename T>
    requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
  [[nodiscard]] std::optional<T> parse_number(std::string_view s, int b = 10) noexcept {
    if (b < 2 || b > 36) {
      // std::from_chars requires a base from 2 to 36.
      return std::nullopt;
    }
    T value{};
    const auto* last = s.data() + s.size();
    if (const auto [ptr, ec] = std::from_chars(s.data(), last, value, b);
        ec != std::errc{} || ptr != last) {
      return std::nullopt;
    }
    return value;
  }

  } // namespace wwiv

  // Function Prototypes
  [[nodiscard]] char* stripcolors(const char* str);
  [[nodiscard]] std::string stripcolors(const std::string& orig);
  [[nodiscard]] unsigned char upcase(unsigned char ch);
  [[nodiscard]] unsigned char locase(unsigned char ch);

  void properize(char* text);
  [[nodiscard]] std::string properize(const std::string& text);

  extern const char* DELIMS_WHITE;

  /** returns true if needle is found in haystack ,ignoring case */
  [[nodiscard]] bool ifind_first(std::string_view haystack, std::string_view needle) noexcept;

#ifdef _WIN32
  char* strcasestr(const char* haystack, const char* needle);

#else // _WIN32
  char* strupr(char* s);
  char* strrev(char* s);

#endif // _WIN32

#endif // __INCLUDED_STRINGS_H__
