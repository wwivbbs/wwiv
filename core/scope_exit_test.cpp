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
#include "core/scope_exit.h"
#include <type_traits>
#include <utility>

using wwiv::core::ScopeExit;
using wwiv::core::finally;

TEST(ScopeExitTest, Basic) {
  auto committed = false;
  auto f = [&] { committed = true; };
  {
    ScopeExit e(f);
    ASSERT_FALSE(committed);
  }
  ASSERT_TRUE(committed);
}

TEST(ScopeExitTest, BasicFinally) {
  auto committed = false;
  auto f = [&] { committed = true; };
  {
    auto e = finally(f);
    ASSERT_FALSE(committed);
  }
  ASSERT_TRUE(committed);
}

TEST(ScopeExitTest, MoveConstruct_RunsOnce) {
  auto count = 0;
  {
    ScopeExit a([&] { ++count; });
    ScopeExit b(std::move(a));
    EXPECT_EQ(0, count);
  }
  EXPECT_EQ(1, count);
}

TEST(ScopeExitTest, MoveConstruct_Finally) {
  auto count = 0;
  {
    auto a = finally([&] { ++count; });
    auto b = std::move(a);
    EXPECT_EQ(0, count);
  }
  EXPECT_EQ(1, count);
}

TEST(ScopeExitTest, Release) {
  auto count = 0;
  {
    auto e = finally([&] { ++count; });
    e.release();
  }
  EXPECT_EQ(0, count);
}

TEST(ScopeExitTest, FunctionPointer) {
  static int calls = 0;
  calls = 0;
  {
    auto e = finally(+[] { ++calls; });
  }
  EXPECT_EQ(1, calls);
}

TEST(ScopeExitTest, StoresTheLambda) {
  // No std::function: the guard holds the lambda itself, plus its flag.
  int x = 0;
  auto f = [&x] { ++x; };
  using Guard = decltype(finally(f));
  static_assert(std::is_same_v<Guard, ScopeExit<decltype(f)>>);
  static_assert(sizeof(Guard) <= sizeof(f) + alignof(decltype(f)));
  static_assert(!std::is_copy_constructible_v<Guard>);
  static_assert(!std::is_move_assignable_v<Guard>);
}

// True if ScopeExit<F> satisfies its constraints.
template <class F> concept CanGuard = requires { typename ScopeExit<F>; };

TEST(ScopeExitTest, LvalueOnlyFunctor) {
  // The guard calls its stored functor as an lvalue.
  struct Cleanup {
    int* count;
    void operator()() & { ++*count; }
  };
  struct RvalueOnly {
    void operator()() && {}
  };
  static_assert(CanGuard<Cleanup>);
  static_assert(!CanGuard<RvalueOnly>);

  auto count = 0;
  {
    auto e = finally(Cleanup{&count});
  }
  EXPECT_EQ(1, count);
}
