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
#include "core/eventbus.h"
#include <iostream>

using namespace wwiv::core;

class EventBusTest : public ::testing::Test {
public:
  EventBus b;
};

struct MessagePosted {
  int num;
};

TEST_F(EventBusTest, Function) {
  auto num = 1;
  b.add_handler<MessagePosted>([&num](MessagePosted m) { num += m.num; });

  const MessagePosted m{1};
  b.invoke(m);
  EXPECT_EQ(2, num);
}

TEST_F(EventBusTest, Function_Zero_Args) {
  auto num = 1;
  b.add_handler<MessagePosted>([&num]() { num++; });

  const MessagePosted m{1};
  b.invoke(m);
  EXPECT_EQ(2, num);
}
TEST_F(EventBusTest, Function_Const) {
  auto num = 1;
  b.add_handler<MessagePosted>([&num](const MessagePosted& m) { num += m.num; });

  const MessagePosted m{1};
  b.invoke(m);
  EXPECT_EQ(2, num);
}
TEST_F(EventBusTest, Function_Any) {
  auto num = 1;
  b.add_handler<MessagePosted>([&num](std::any m) {
    const auto n = std::any_cast<MessagePosted>(m).num;
    std::cout << "n: " << n << std::endl;
    num += n;
  });

  const MessagePosted m{1};
  b.invoke(m);
  EXPECT_EQ(2, num);
}

static int method_num = 1;
void Method(MessagePosted m) { method_num += m.num; };

TEST_F(EventBusTest, Method) {
  b.add_handler<MessagePosted>(Method);

  const MessagePosted m{1};
  b.invoke(m);
  EXPECT_EQ(2, method_num);
}

TEST_F(EventBusTest, Class) {
  struct Empty {
    int x;
  };

  class Class {
  public:
    int num{1};
    void Method(MessagePosted m) { num += m.num; }
  };

  Class c;
  b.add_handler<MessagePosted>(&Class::Method, &c);
  b.invoke(MessagePosted{1});
  EXPECT_EQ(2, c.num);
}

TEST_F(EventBusTest, Class_ByValue) {
  // The bus keeps its own copy of an instance passed by value, and calls
  // non-const member functions on it.
  class Counter {
  public:
    explicit Counter(int* total) : total_(total) {}
    void Method(MessagePosted m) {
      num_ += m.num;
      *total_ = num_;
    }

  private:
    int num_{0};
    int* total_;
  };

  int total = 0;
  b.add_handler<MessagePosted>(&Counter::Method, Counter(&total));
  b.invoke(MessagePosted{1});
  b.invoke(MessagePosted{2});
  EXPECT_EQ(3, total);
}

TEST_F(EventBusTest, MutableLambda) {
  // The bus keeps its own copy of the handler, which may change its own state.
  int sum = 0;
  int calls = 0;
  b.add_handler<MessagePosted>([&sum, n = 0](MessagePosted m) mutable {
    n += m.num;
    sum = n;
  });
  b.add_handler<MessagePosted>([&calls, c = 0]() mutable { calls = ++c; });
  b.invoke(MessagePosted{1});
  b.invoke(MessagePosted{2});
  EXPECT_EQ(3, sum);
  EXPECT_EQ(2, calls);
}
