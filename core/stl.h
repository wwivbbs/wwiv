/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2014-2022, WWIV Software Services           */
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
#ifndef INCLUDED_CORE_STL_H
#define INCLUDED_CORE_STL_H

#include "core/log.h"
#include "core/os.h"
#include "core/strings.h"
#include <algorithm>
#include <concepts>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace wwiv::stl {

template <typename C>
bool contains(C const& container, typename C::const_reference key) {
  return std::find(std::begin(container), std::end(container), key) != std::end(container);
}

template <typename K, typename V, typename C, typename A>
bool contains(std::map<K, V, C, A> const& m, K const& key) {
  return m.find(key) != std::end(m);
}

// Partial specialization for maps with string keys (allows using const char* for lookup values)
template <typename V, typename C, typename A>
bool contains(std::map<std::string, V, C, A> const& m, const std::string& key) {
  return m.find(key) != std::end(m);
}

// Partial specialization for maps with const string keys.
template <typename V, typename C, typename A>
bool contains(std::map<const std::string, V, C, A> const& m, const std::string& key) {
  return m.find(key) != std::end(m);
}

struct ci_less {
  bool operator()(const std::string& left, const std::string& right) const {
    return strcasecmp(left.c_str(), right.c_str()) < 0;
  }
};

template <typename C>
typename C::mapped_type get_or_default(C const& c,
                                       const typename C::key_type& key,
                                       const typename C::mapped_type default_value) {
  typename C::const_iterator iter = c.find(key);
  if (iter == std::end(c)) {
    return default_value;
  }
  return iter->second;
}

/**
 * Converts v to T, stopping the program with a CHECK failure if v's value
 * doesn't fit in T (std::in_range compares signed and unsigned values
 * correctly).
 */
template <std::integral T, std::integral U>
[[nodiscard]] T checked_narrow(U v) {
  CHECK(std::in_range<T>(v)) << "checked_narrow: " << +v << " doesn't fit";
  return static_cast<T>(v);
}

/**
 * Returns c's size as T, stopping the program with a CHECK failure if it
 * doesn't fit. For example size_as<uint32_t>(text) for a packet length.
 */
template <std::integral T, typename C>
[[nodiscard]] T size_as(const C& c) {
  return checked_narrow<T>(std::size(c));
}

// C++20 std::ssize. WWIV used to define its own copy; this keeps existing
// wwiv::stl::ssize calls working, and unqualified calls on std containers (which
// also find std::ssize by ADL) resolve to the same function.
using std::ssize;

template <typename C>
int size_int(const C& c) {
  return static_cast<int>(::wwiv::stl::ssize(c));
}

template <typename C, typename S = std::size_t, typename R>
bool insert_at(C& c, S pos, R r) {
  auto n = static_cast<decltype(c.size())>(pos);

  if (n < 0 || n > c.size()) {
    return false;
  }
  auto it = std::begin(c);
  std::advance(it, n);
  c.insert(it, r);
  return true;
}

template <typename C, typename S = std::size_t>
bool erase_at(C& c, S on) {
  auto n = static_cast<decltype(c.size())>(on);
  if (n >= c.size()) {
    return false;
  }
  auto it = std::begin(c);
  std::advance(it, n);
  c.erase(it);
  return true;
}

// Specialization for std::map
template <typename K, typename V, typename C, class A=std::allocator<C>>
auto at(std::map<K, V, C, A> const& map, typename std::decay<K>::type key) ->
const V& {
  
  const auto pos = map.find(key);
  if (pos != std::end(map)) {
    return pos->second;
  }
  LOG(ERROR) << "Caught std::out_of_range on pos: " << key;
  LOG(ERROR) << wwiv::os::stacktrace();
  DLOG(FATAL) << "Terminating in debug build.";
  throw std::out_of_range("Out of range on key");
}

// Specialization for std::map
template <typename K, typename V, typename C, class A=std::allocator<C>>
auto at(std::map<K, V, C, A> & map, typename std::decay<K>::type key) ->
V& {
  
  auto pos = map.find(key);
  if (pos != std::end(map)) {
    return pos->second;
  }
  LOG(ERROR) << "Caught std::out_of_range on pos: " << key;
  LOG(ERROR) << wwiv::os::stacktrace();
  DLOG(FATAL) << "Terminating in debug build.";
  throw std::out_of_range("Out of range on key");
}


template <typename C, class Allocator=std::allocator<C>>
typename C::const_reference at(C const& container, typename C::size_type pos) {
  try {
    return container.at(pos);
  } catch (const std::out_of_range&) {
    LOG(ERROR) << "Caught std::out_of_range on pos: " << pos;
    LOG(ERROR) << wwiv::os::stacktrace();
    DLOG(FATAL) << "Terminating in debug build.";
    throw;
  }
}

/**
 * like Container::at except will log a stack trace on failure before
 * logging an exception.
 */
template <typename C, class Allocator=std::allocator<C>>
typename C::reference at(C& container, typename C::size_type pos) {
  try {
    return container.at(pos);
  } catch (const std::out_of_range&) {
    LOG(ERROR) << "Caught std::out_of_range on pos: " << pos;
    LOG(ERROR) << wwiv::os::stacktrace();
    DLOG(FATAL) << "Terminating in debug build.";
    throw;
  }
}

/**
 * like Container::at except returns an optional of the value type the
 * container returns.
 */
template <typename C, class Allocator=std::allocator<C>>
std::optional<typename C::value_type> optional_at(C& container, typename C::size_type pos) {
  try {
    return container.at(pos);
  } catch (const std::out_of_range&) {
    return std::nullopt;
  }
}


} // namespace


#endif