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
#include "common/mouse.h"

#include "gtest/gtest.h"

using namespace wwiv::common;

TEST(MouseTest, Sgr_LeftPress) {
  const auto e = parse_sgr_mouse_sequence("[<0;10;5M");
  ASSERT_TRUE(e.has_value());
  EXPECT_EQ(0, e->button);
  EXPECT_EQ(10, e->x);
  EXPECT_EQ(5, e->y);
  EXPECT_TRUE(e->press);
  EXPECT_TRUE(is_left_button_press(*e));
}

TEST(MouseTest, Sgr_Release) {
  const auto e = parse_sgr_mouse_sequence("[<0;10;5m");
  ASSERT_TRUE(e.has_value());
  EXPECT_FALSE(e->press);
  EXPECT_FALSE(is_left_button_press(*e));
}

TEST(MouseTest, Sgr_LargeCoordinates) {
  const auto e = parse_sgr_mouse_sequence("[<0;300;120M");
  ASSERT_TRUE(e.has_value());
  EXPECT_EQ(300, e->x);
  EXPECT_EQ(120, e->y);
}

TEST(MouseTest, Sgr_OtherButtons_NotLeftPress) {
  EXPECT_FALSE(is_left_button_press(parse_sgr_mouse_sequence("[<1;1;1M").value()));  // middle
  EXPECT_FALSE(is_left_button_press(parse_sgr_mouse_sequence("[<2;1;1M").value()));  // right
  EXPECT_FALSE(is_left_button_press(parse_sgr_mouse_sequence("[<32;1;1M").value())); // drag
  EXPECT_FALSE(is_left_button_press(parse_sgr_mouse_sequence("[<64;1;1M").value())); // wheel up
  EXPECT_FALSE(is_left_button_press(parse_sgr_mouse_sequence("[<65;1;1M").value())); // wheel down
}

TEST(MouseTest, Sgr_ModifiersStillLeftPress) {
  EXPECT_TRUE(is_left_button_press(parse_sgr_mouse_sequence("[<4;1;1M").value()));  // shift
  EXPECT_TRUE(is_left_button_press(parse_sgr_mouse_sequence("[<16;1;1M").value())); // ctrl
}

TEST(MouseTest, Sgr_Malformed) {
  EXPECT_FALSE(parse_sgr_mouse_sequence("").has_value());
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;10M").has_value());     // two params
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;10;5;1M").has_value()); // four params
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;10;5").has_value());    // no final
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;10;5X").has_value());   // bad final
  EXPECT_FALSE(parse_sgr_mouse_sequence("[0;10;5M").has_value());    // no '<'
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<;10;5M").has_value());    // empty param
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;;5M").has_value());
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;10;M").has_value());
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;a0;5M").has_value()); // junk
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;0;5M").has_value());  // 0 is not a column
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;10;0M").has_value());
  EXPECT_FALSE(parse_sgr_mouse_sequence("[<0;99999;5M").has_value()); // too big
}

TEST(MouseTest, Legacy_LeftPressAndRelease) {
  // ESC [ M <space> ! ! is a left press at 1,1.
  const auto press = decode_legacy_mouse_bytes(32, 33, 33);
  ASSERT_TRUE(press.has_value());
  EXPECT_EQ(1, press->x);
  EXPECT_EQ(1, press->y);
  EXPECT_TRUE(is_left_button_press(*press));

  const auto release = decode_legacy_mouse_bytes(32 + 3, 42, 37);
  ASSERT_TRUE(release.has_value());
  EXPECT_EQ(10, release->x);
  EXPECT_EQ(5, release->y);
  EXPECT_FALSE(release->press);
  EXPECT_FALSE(is_left_button_press(*release));
}

TEST(MouseTest, Legacy_Invalid) {
  EXPECT_FALSE(decode_legacy_mouse_bytes(31, 33, 33).has_value());
  EXPECT_FALSE(decode_legacy_mouse_bytes(32, 32, 33).has_value());
  EXPECT_FALSE(decode_legacy_mouse_bytes(32, 33, 256).has_value());
}
