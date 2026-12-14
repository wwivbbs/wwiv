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

TEST(ScopeExitTest, Empty) {
  // Should not crash on exit.
  ScopeExit e;
}

TEST(ScopeExitTest, Swap) {
  auto committed = false;
  auto f = [&] { committed = true; };
  {
    ScopeExit e;
    e.swap(f);
    ASSERT_FALSE(committed);
  }
  ASSERT_TRUE(committed);
}

TEST(ScopeExitTest, MoveConstruct_RunsOnce) {
  // The moved-from guard used to keep invoke_ set, call its now-empty
  // std::function on exit and terminate.
  auto count = 0;
  {
    ScopeExit<> a([&] { ++count; });
    ScopeExit<> b(std::move(a));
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

TEST(ScopeExitTest, MoveAssign) {
  // Move assignment used to call the function instead of assigning it.
  auto first = 0;
  auto second = 0;
  {
    ScopeExit<> a([&] { ++first; });
    ScopeExit<> b([&] { ++second; });
    a = std::move(b);
    // a's own function runs when it is replaced.
    EXPECT_EQ(1, first);
    EXPECT_EQ(0, second);
  }
  EXPECT_EQ(1, first);
  EXPECT_EQ(1, second);
}

TEST(ScopeExitTest, MoveAssign_FromEmpty) {
  auto count = 0;
  {
    ScopeExit<> a([&] { ++count; });
    ScopeExit<> empty;
    a = std::move(empty);
    EXPECT_EQ(1, count);
  }
  EXPECT_EQ(1, count);
}
