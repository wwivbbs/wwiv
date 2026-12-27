/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services              */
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
#include "bbs/bbs_event_handlers.h"
#include "bbs/chat_fixture.h"
#include "bbs/chat_view.h"
#include "bbs/instmsg.h"
#include "common/common_events.h"
#include "common/output.h"
#include "core/datetime.h"
#include "core/eventbus.h"
#include "core/os.h"
#include "core/strings.h"
#include "sdk/ansi/ansi.h"
#include "sdk/ansi/framebuffer.h"
#include "sdk/chat_line.h"
#include "sdk/user.h"

#include "gtest/gtest.h"
#include <algorithm>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::ansi;
using namespace wwiv::strings;

TEST(ChatViewTest, Format) {
  User u{};
  u.set_flag(User::twentyFourHourClock);
  chat_line_t line{chat_line_type_t::message, daten_t_now(), "Rob", chat_source_t::local, "hi"};
  const auto show = [&] { return stripcolors(format_chat_line(line, u)).substr(6); };
  EXPECT_EQ("<Rob> hi", show());
  line.type = chat_line_type_t::whisper;
  EXPECT_EQ("[from Rob] hi", show());
  line.source = chat_source_t::irc;
  line.type = chat_line_type_t::message;
  EXPECT_EQ("<Rob@irc> hi", show());
  line.type = chat_line_type_t::action;
  line.text = "Rob waves";
  EXPECT_EQ("* Rob@irc waves", show());
  line.text = "There goes Rob";
  EXPECT_EQ("* There goes Rob", show());
}

// Channels linked to IRC.

TEST(WrapChatLineTest, Wraps) {
  typedef std::vector<std::string> Rows;
  EXPECT_EQ(Rows{""}, wrap_chat_line("", 10));
  EXPECT_EQ(Rows{"0123456789"}, wrap_chat_line("0123456789", 10));
  EXPECT_EQ((Rows{"one two", "three"}), wrap_chat_line("one two three", 10));
  EXPECT_EQ((Rows{"one two", "three"}), wrap_chat_line("one two three", 7));
  EXPECT_EQ((Rows{"0123456789", "ab"}), wrap_chat_line("0123456789ab", 10));
  EXPECT_EQ((Rows{"a", "0123456789", "b"}), wrap_chat_line("a 0123456789b", 10));
}

TEST(WrapChatLineTest, Colors) {
  typedef std::vector<std::string> Rows;
  EXPECT_EQ(Rows{"|#1one|17|15 two"}, wrap_chat_line("|#1one|17|15 two", 7));
  EXPECT_EQ((Rows{"|#1one|12", "|#1|12two"}), wrap_chat_line("|#1one|12 two", 5));
  EXPECT_EQ((Rows{"|12one", "|12t|#2wo", "|#2three"}), wrap_chat_line("|12one t|#2wo three", 5));
  EXPECT_EQ((Rows{"\x03"
                  "1on",
                  "\x03"
                  "1e"}),
            wrap_chat_line("\x03"
                           "1one",
                           2));
  // Only the last color of each kind matters.
  EXPECT_EQ((Rows{"|12a|13b|17c|18d", "|13|18e"}), wrap_chat_line("|12a|13b|17c|18de", 4));
  // These aren't colors.
  EXPECT_EQ((Rows{"|x", "||"}), wrap_chat_line("|x||", 2));
}

// The full-screen view, on an 80x24 screen: row 1 is the header, 3 to 21 the
// conversation, 22 the bar with the status, and 23 and 24 are for typing.
class FullScreenChatTest : public ChatRoomTest {
protected:
  void SetUp() override {
    ChatRoomTest::SetUp();
    helper.user()->clear_flag(User::chatLineMode);
    helper.user()->screen_width(80);
    helper.user()->screen_lines(25);
    helper.sess().num_screen_lines(25);
  }

  // What's on the caller's screen now.
  std::vector<std::string> Screen() {
    bout.flush();
    raw_ += helper.io()->rcaptured();
    FrameBuffer fb(80);
    Ansi ansi(&fb, {}, 0x07);
    ansi.write(raw_);
    ansi.close();
    std::vector<std::string> rows;
    for (auto i = 0; i < 24; i++) {
      auto text = i < fb.rows() ? fb.row_as_text(i) : "";
      std::replace(text.begin(), text.end(), '\0', ' ');
      rows.push_back(StringTrimEnd(text));
    }
    return rows;
  }

  // Types keys, and saves the screen afterwards.
  void Step(const std::string& keys) {
    steps_.push_back([this, keys] { Type(keys); });
    Snapshot();
  }
  // The same for keys like the arrows, which only a remote caller can type here.
  void RemoteStep(const std::string& keys) {
    steps_.push_back([this, keys] {
      a()->sess().incom(true);
      a()->sess().ok_modem_stuff(true);
      helper.io()->push_remote_keys(keys);
    });
    Snapshot();
  }
  void Snapshot() {
    steps_.push_back([this] { screens_.push_back(Screen()); });
  }

  static void Receive(const std::string& text) {
    send_chat_line_to_node(
        *a()->config(), 42,
        {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local, text}, 13, 3);
    GetMessages();
  }

  // The rows of the screen as one string.
  static std::string All(const std::vector<std::string>& rows) {
    std::string s;
    for (const auto& row : rows) {
      s += StrCat(row, "\n");
    }
    return s;
  }

  std::vector<std::function<void()>> steps_;
  std::vector<std::vector<std::string>> screens_;
  std::string raw_;
};

TEST_F(FullScreenChatTest, Layout) {
  Step("");
  Step("hello there\r");
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  const auto& s = screens_[0];
  EXPECT_TRUE(s[0].starts_with("Channel 1")) << All(s);
  EXPECT_TRUE(s[0].ends_with("/help for help")) << All(s);
  EXPECT_TRUE(Has(s[3], "You are in Channel 1")) << All(s);
  EXPECT_EQ(">", s[22]) << All(s);
  EXPECT_TRUE(Has(screens_[1][6], "<Alice> hello there")) << All(screens_[1]);
  EXPECT_EQ(">", screens_[1][22]) << All(screens_[1]);
  // It's gone once they leave.
  EXPECT_FALSE(Has(All(Screen()), "hello there")) << All(Screen());
  EXPECT_TRUE(Has(All(Screen()), "Exiting Chatroom")) << All(Screen());
}

TEST_F(FullScreenChatTest, MessageWhileTyping) {
  Step("half");
  steps_.push_back([] { Receive("hi all"); });
  Step(" done");
  Step("\r");
  ChatWithSteps(steps_);
  ASSERT_EQ(3u, screens_.size());
  EXPECT_EQ("> half", screens_[0][22]) << All(screens_[0]);
  EXPECT_TRUE(Has(All(screens_[1]), "<Carol> hi all")) << All(screens_[1]);
  EXPECT_EQ("> half done", screens_[1][22]) << All(screens_[1]);
  EXPECT_TRUE(Has(All(screens_[2]), "<Alice> half done")) << All(screens_[2]);
}

TEST_F(FullScreenChatTest, TypesOnTwoRows) {
  // The first row has room for 77 after the prompt.
  const auto text = StrCat(std::string(77, 'a'), "bcd");
  Step(text);
  Step("\b\b\b\be");
  Step("\x18"); // CTRL-X
  ChatWithSteps(steps_);
  ASSERT_EQ(3u, screens_.size());
  EXPECT_EQ(StrCat("> ", std::string(77, 'a')), screens_[0][22]) << All(screens_[0]);
  EXPECT_EQ("bcd", screens_[0][23]) << All(screens_[0]);
  EXPECT_EQ(StrCat("> ", std::string(76, 'a'), "e"), screens_[1][22]) << All(screens_[1]);
  EXPECT_EQ("", screens_[1][23]) << All(screens_[1]);
  EXPECT_EQ(">", screens_[2][22]) << All(screens_[2]);
}

TEST_F(FullScreenChatTest, ScrollsBack) {
  for (auto i = 100; i < 150; i++) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local,
                    StrCat("line", i)},
                   200);
  }
  Step("");
  RemoteStep("\x1b[A");
  steps_.push_back([] { Receive("new one"); });
  Snapshot();
  RemoteStep("\x1b[B\x1b[B\x1b[B");
  steps_.push_back([] { Receive("newer"); });
  Snapshot();
  ChatWithSteps(steps_);
  ASSERT_EQ(5u, screens_.size());
  EXPECT_TRUE(Has(screens_[0][2], "line135")) << All(screens_[0]);
  EXPECT_TRUE(Has(screens_[0][16], "line149")) << All(screens_[0]);
  EXPECT_TRUE(Has(screens_[0][21], "PgUp for older")) << All(screens_[0]);
  EXPECT_TRUE(Has(screens_[1][2], "line134")) << All(screens_[1]);
  EXPECT_TRUE(Has(screens_[1][21], "PgDn for newer")) << All(screens_[1]);
  EXPECT_TRUE(Has(screens_[2][2], "line134")) << All(screens_[2]);
  EXPECT_TRUE(Has(screens_[2][21], "1 new, PgDn to see")) << All(screens_[2]);
  EXPECT_TRUE(Has(screens_[3][20], "new one")) << All(screens_[3]);
  EXPECT_TRUE(Has(screens_[3][21], "PgUp for older")) << All(screens_[3]);
  EXPECT_TRUE(Has(screens_[4][20], "newer")) << All(screens_[4]);
}

// Commands that show a lot use the screen, then chat comes back.
TEST_F(FullScreenChatTest, Command) {
  Step("one\r");
  // The space is for the pause after the list.
  Step("/list\r ");
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  EXPECT_TRUE(Has(raw_, "Users in channel")) << raw_;
  EXPECT_FALSE(Has(All(screens_[1]), "Users in channel")) << All(screens_[1]);
  EXPECT_TRUE(Has(All(screens_[1]), "<Alice> one")) << All(screens_[1]);
}

TEST_F(FullScreenChatTest, Join) {
  Step("/join 2\r");
  Step("/join 9\r");
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  EXPECT_TRUE(screens_[0][0].starts_with("Channel 2")) << All(screens_[0]);
  EXPECT_TRUE(Has(All(screens_[0]), "You are in Channel 2")) << All(screens_[0]);
  EXPECT_TRUE(screens_[1][0].starts_with("Channel 2")) << All(screens_[1]);
  EXPECT_TRUE(Has(All(screens_[1]), "A security level of 100 is required")) << All(screens_[1]);
}

TEST_F(FullScreenChatTest, NewCountsMessages) {
  for (auto i = 0; i < 30; i++) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local, "old"},
                   200);
  }
  Step("");
  RemoteStep("\x1b[A");
  // Each takes four rows.
  steps_.push_back([] { Receive(std::string(200, 'a')); });
  steps_.push_back([] { Receive(std::string(200, 'b')); });
  Snapshot();
  RemoteStep("\x1b[B\x1b[B\x1b[B\x1b[B\x1b[B");
  RemoteStep("\x1b[B");
  ChatWithSteps(steps_);
  ASSERT_EQ(5u, screens_.size());
  EXPECT_TRUE(Has(screens_[2][21], "2 new, PgDn to see")) << All(screens_[2]);
  EXPECT_TRUE(Has(screens_[3][21], "1 new, PgDn to see")) << All(screens_[3]);
  EXPECT_TRUE(Has(screens_[4][21], "PgDn for newer")) << All(screens_[4]);
}

TEST_F(FullScreenChatTest, HistoryIsDrawnOnce) {
  for (auto channel = 1; channel <= 2; channel++) {
    for (auto i = 0; i < 200; i++) {
      send_chat_line(*a()->config(), channel,
                     {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local,
                      StrCat("line", i)},
                     200);
    }
  }
  Step("");
  size_t before = 0;
  steps_.push_back([&] { before = raw_.size(); });
  Step("/join 2\r");
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  EXPECT_TRUE(Has(screens_[1][16], "line199")) << All(screens_[1]);
  EXPECT_LT(raw_.size() - before, 10000u);
}

// It writes over the screen, so there's a pause before chat is drawn again.
TEST_F(FullScreenChatTest, TimeLeft) {
  wwiv::bbs::bbs_callbacks();
  Step("half");
  // The space is for the pause.
  Step("\x14 ");
  Step("\x18"); // CTRL-X
  ChatWithSteps(steps_);
  ASSERT_EQ(3u, screens_.size());
  EXPECT_TRUE(Has(raw_, "More?")) << raw_;
  EXPECT_TRUE(screens_[1][0].starts_with("Channel 1")) << All(screens_[1]);
  EXPECT_EQ("> half", screens_[1][22]) << All(screens_[1]);
}

// Once while it's shown, and once at the end.
TEST_F(FullScreenChatTest, LongListsPause) {
  helper.user()->set_flag(User::pauseOnPage);
  helper.user()->screen_lines(12);
  helper.sess().num_screen_lines(12);
  Step("/list\r  ");
  ChatWithSteps(steps_);
  const auto first = raw_.find("More?");
  ASSERT_NE(std::string::npos, first) << raw_;
  EXPECT_NE(std::string::npos, raw_.find("More?", first + 1)) << raw_;
}

TEST_F(FullScreenChatTest, SmallScreenUsesLineMode) {
  helper.user()->screen_lines(10);
  Step("");
  ChatWithSteps(steps_);
  EXPECT_FALSE(Has(All(screens_[0]), "/help for help\n")) << All(screens_[0]);
}

TEST_F(FullScreenChatTest, CodesAreJustText) {
  steps_.push_back([] { Receive("a|[2Jb|[1;1Hc"); });
  // Wraps between the @ and the x.
  steps_.push_back([] { Receive(StrCat(std::string(77, 'a'), "|@x")); });
  steps_.push_back([] { Receive("end|@"); });
  Snapshot();
  ChatWithSteps(steps_);
  ASSERT_EQ(1u, screens_.size());
  const auto& s = screens_[0];
  EXPECT_TRUE(s[0].starts_with("Channel 1")) << All(s);
  EXPECT_TRUE(Has(All(s), "<Carol> a|[2Jb|[1;1Hc\n")) << All(s);
  EXPECT_TRUE(Has(All(s), "a|@\nx\n")) << All(s);
  EXPECT_TRUE(Has(All(s), "<Carol> end|@\n")) << All(s);
}

// Or they wouldn't know that what they say is public.
TEST_F(FullScreenChatTest, IntroIsBelowTheHistory) {
  LinkToIrc(1);
  for (auto i = 0; i < 50; i++) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local,
                    StrCat("line", i)},
                   200);
  }
  Step("");
  ChatWithSteps(steps_);
  ASSERT_EQ(1u, screens_.size());
  const auto s = All(screens_[0]);
  EXPECT_TRUE(Has(s, "line49")) << s;
  EXPECT_LT(s.find("line49"), s.find("This channel is linked to #wwiv on IRC.")) << s;
  EXPECT_TRUE(Has(s, "may keep public logs of it.")) << s;
  EXPECT_TRUE(Has(s, "You are in Channel 1")) << s;
  EXPECT_TRUE(Has(s, "Type /help for help.")) << s;
}

// It waits until the list is gone.
TEST_F(FullScreenChatTest, MessageWhileListingNodes) {
  // The bus can't remove a handler, so this one stays, but does nothing.
  static std::function<void()> on_list;
  bus().add_handler<DisplayMultiInstanceStatus>([] {
    if (on_list) {
      on_list();
    }
  });
  on_list = [] {
    send_chat_line_to_node(
        *a()->config(), 42,
        {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local, "hi all"}, 13, 3);
    // It only looks for messages if it's been a while.
    wwiv::os::sleep_for(std::chrono::milliseconds(5));
  };
  wwiv::bbs::bbs_callbacks();
  // The list is longer than the screen. Only pause at the end.
  helper.user()->clear_flag(User::pauseOnPage);
  steps_.push_back([this] {
    setiia(std::chrono::milliseconds(1));
    Type("\x15 "); // CTRL-U, and the space is for the pause.
  });
  // Once more, so that the message arrives.
  steps_.push_back([] { wwiv::os::sleep_for(std::chrono::milliseconds(5)); });
  Snapshot();
  ChatWithSteps(steps_);
  on_list = {};
  ASSERT_EQ(1u, screens_.size());
  const auto list = raw_.find("User Name");
  const auto pause = raw_.find("More?");
  const auto message = raw_.find("hi all");
  ASSERT_NE(std::string::npos, list) << raw_;
  ASSERT_NE(std::string::npos, pause) << raw_;
  ASSERT_NE(std::string::npos, message) << raw_;
  EXPECT_LT(list, pause) << raw_;
  EXPECT_LT(pause, message) << raw_;
  EXPECT_TRUE(Has(All(screens_[0]), "<Carol> hi all")) << All(screens_[0]);
}

TEST_F(FullScreenChatTest, ChecksForMessagesAsOftenAfterAPause) {
  wwiv::bbs::bbs_callbacks();
  std::chrono::milliseconds after{0};
  Step("\x14 ");
  steps_.push_back([&] {
    after = setiia(std::chrono::milliseconds(0));
    setiia(after);
  });
  ChatWithSteps(steps_);
  EXPECT_TRUE(Has(raw_, "More?")) << raw_;
  EXPECT_EQ(std::chrono::milliseconds(500), after);
}

// CTRL-R draws it all again, and there's nothing to pause for.
TEST_F(FullScreenChatTest, RedrawKey) {
  Step("half");
  size_t before = 0;
  steps_.push_back([&] { before = raw_.size(); });
  Step("\x12");
  Step("\x18"); // CTRL-X
  ChatWithSteps(steps_);
  ASSERT_EQ(3u, screens_.size());
  EXPECT_NE(std::string::npos, raw_.find("\x1b[2J", before)) << raw_;
  EXPECT_FALSE(Has(raw_, "More?")) << raw_;
  EXPECT_EQ(screens_[0], screens_[1]) << All(screens_[1]);
}

// The user's settings may be for a larger screen than the local one.
TEST_F(FullScreenChatTest, LargerThanTheConsole) {
  helper.user()->screen_width(132);
  helper.user()->screen_lines(50);
  Step("half");
  Step("\x18"); // CTRL-X
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  const auto& s = screens_[0];
  EXPECT_TRUE(s[0].ends_with("/help for help")) << All(s);
  EXPECT_TRUE(Has(s[3], "You are in Channel 1")) << All(s);
  EXPECT_EQ("> half", s[22]) << All(s);
}

// Lines that are on the screen, or that are gone, aren't new anymore.
TEST_F(FullScreenChatTest, NewWhenOldLinesAreDropped) {
  for (auto i = 0; i < 30; i++) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local, "old"},
                   200);
  }
  Step("");
  RemoteStep("\x1b[A");
  steps_.push_back([] { Receive("first"); });
  // Takes 1970 of the 2000 rows that are kept.
  steps_.push_back([] { Receive(std::string(79 * 1969, 'a')); });
  Snapshot();
  steps_.push_back([] {
    for (auto i = 0; i < 15; i++) {
      Receive("last");
    }
  });
  Snapshot();
  ChatWithSteps(steps_);
  ASSERT_EQ(4u, screens_.size());
  EXPECT_TRUE(Has(screens_[2][21], "2 new, PgDn to see")) << All(screens_[2]);
  EXPECT_TRUE(Has(screens_[3][14 + 2], "first")) << All(screens_[3]);
  EXPECT_TRUE(Has(screens_[3][21], " 15 new, PgDn to see")) << All(screens_[3]);
}

TEST_F(FullScreenChatTest, InputWithABackground) {
  helper.user()->color(1, 0x1f);
  Step("a b");
  std::string raw;
  steps_.push_back([&] { raw = raw_; });
  Step("\x18"); // CTRL-X
  ChatWithSteps(steps_);
  FrameBuffer fb(80);
  Ansi ansi(&fb, {}, 0x07);
  ansi.write(raw);
  ansi.close();
  const auto row = fb.row_char_and_attr(22);
  for (auto i = 2; i < 79; i++) {
    EXPECT_EQ(0x10, (row.at(i) >> 8) & 0xf0) << i;
  }
}
