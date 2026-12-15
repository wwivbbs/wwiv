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
#include "gtest/gtest.h"
#include "core/stl.h"
#include <deque>
#include <map>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

using namespace wwiv::stl;

TEST(StlTest, Contains_VectorInts) {
  const std::vector<int> ints = { 1, 2, 3 };

  EXPECT_TRUE(contains(ints, 1));
  EXPECT_FALSE(contains(ints, 0));
  EXPECT_FALSE(contains(ints, 4));
}

TEST(StlTest, Contains_VectorStrings) {
  const std::vector<std::string> strings = { "one", "two", "three" };

  EXPECT_TRUE(contains(strings, "one"));
  EXPECT_FALSE(contains(strings, ""));
  EXPECT_FALSE(contains(strings, "four"));
}

TEST(StlTest, Contains_MapStringInts) {
  const std::map<std::string, int> ints = { { "one", 1}, {"two", 2}, {"three", 3} };

  EXPECT_TRUE(contains(ints, "one"));
  EXPECT_FALSE(contains(ints, "zero"));
}

TEST(StlTest, Contains_MapStringStrings) {
  const std::map<std::string, std::string> strings = { { "one", "1" }, { "two", "2" }, { "three", "3" } };

  EXPECT_TRUE(contains(strings, "one"));
  EXPECT_FALSE(contains(strings, "zero"));
}

TEST(StlTest, Contains_MapIntInts) {
  const std::map<int, int> ints = { { 0, 1}, {1, 2}, {2, 3} };

  EXPECT_TRUE(contains(ints, 1));
  EXPECT_FALSE(contains(ints, 3));
}

TEST(StlTest, Contains_MapConstStringStrings) {
  const std::map<const std::string, std::string> strings = {{"one", "1"},{"two", "2"},{"three", "3"}};

  EXPECT_TRUE(contains(strings, "one"));
  EXPECT_FALSE(contains(strings, "zero"));
}

TEST(StlTest, SizeAsInt) {
  const std::vector<int> v = {1, 2, 3};
  const auto vs = wwiv::stl::ssize(v);
  EXPECT_EQ(3, vs);
}

TEST(StlTest, SizeAs) {
  const std::vector<int> v = {1, 2, 3};
  const auto i32 = size_as<int32_t>(v);
  static_assert(std::is_same_v<decltype(i32), const int32_t>);
  EXPECT_EQ(3, i32);
  EXPECT_EQ(3u, size_as<uint32_t>(v));
  EXPECT_EQ(3, size_as<int16_t>(v));
  EXPECT_EQ(3, size_as<int8_t>(v));
  EXPECT_EQ(3, size_as<int8_t>(std::string("abc")));
}

TEST(StlTest, CheckedNarrow) {
  EXPECT_EQ(127, checked_narrow<int8_t>(127));
  EXPECT_EQ(-128, checked_narrow<int8_t>(-128));
  EXPECT_EQ(255u, checked_narrow<uint8_t>(255u));
  EXPECT_EQ(0u, checked_narrow<uint32_t>(int64_t{0}));
}

TEST(StlDeathTest, CheckedNarrow_DoesNotFit) {
  EXPECT_DEATH((void)checked_narrow<int8_t>(128), "");
  // Negative values never fit an unsigned type.
  EXPECT_DEATH((void)checked_narrow<uint32_t>(-1), "");
  EXPECT_DEATH((void)size_as<int8_t>(std::string(200, 'x')), "");
}

TEST(StlTest, InsertAt) {
  struct Foo { int a; };
  std::vector<Foo> v = {Foo{1}};
  const std::vector<Foo>::size_type pos = 0;
  insert_at(v, pos, Foo{0});
  EXPECT_EQ(0, v[0].a);
  EXPECT_EQ(1, v[1].a);
}

TEST(StlTest, EraseAt) {
  struct Foo { int a; };
  std::vector<Foo> v = {Foo{0}, Foo{1}, Foo{2}};
  const std::vector<Foo>::size_type pos = 1;
  erase_at(v, pos);
  EXPECT_EQ(0, v[0].a);
  EXPECT_EQ(2, v[1].a);
}


TEST(StlTest, At_Vector_Smoke) {
  // ReSharper disable once CppLocalVariableMayBeConst
  /**NOCONST */ std::vector<int> v{ 1, 2, 3 };

  EXPECT_EQ(1, at(v, 0));
}

TEST(StlTest, At_Vector_Smoke_Const) {
  const std::vector<int> v{ 1, 2, 3 };

  EXPECT_EQ(1, at(v, 0));
}

TEST(StlTest, At_Dequeue_Smoke_Const) {
  const std::deque<int> v{ 1, 2, 3 };

  EXPECT_EQ(1, at(v, 0));
}

TEST(StlTest, At_Map_Smoke_Const) {
  const std::map<int, char> v{ {1,'a'}, {2,'b'}, {3,'c'} };

  EXPECT_EQ('a', at(v, 1));
}

//TEST(StlTest, At_Map_Death) {
//  const std::map<int, char> v{ {1,'a'}, {2,'b'}, {3,'c'} };
//
//  EXPECT_DEATH_IF_SUPPORTED(at(v, 20), ".*");
//}
