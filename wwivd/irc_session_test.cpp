/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */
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
/**************************************************************************/
#include "gtest/gtest.h"

#include "wwivd/irc_session.h"

#include <chrono>
#include <string>
#include <vector>

using namespace std::chrono_literals;
using namespace wwiv::sdk;
using namespace wwiv::wwivd;

typedef std::vector<std::string> Lines;

TEST(IrcMessageTest, Parse) {
  const auto m = parse_irc_message(":rob!~rob@example.com PRIVMSG #wwiv :hello there :)\r");
  EXPECT_EQ("rob", m.nick);
  EXPECT_EQ("PRIVMSG", m.command);
  EXPECT_EQ((Lines{"#wwiv", "hello there :)"}), m.params);
  EXPECT_EQ("", m.param(2));
}

TEST(IrcMessageTest, Parse_NoPrefixAndTags) {
  EXPECT_EQ((Lines{"abc"}), parse_irc_message("PING abc").params);
  const auto m = parse_irc_message("@time=1;x=y :irc.example.com 001  me :");
  EXPECT_EQ("irc.example.com", m.nick);
  EXPECT_EQ("001", m.command);
  EXPECT_EQ((Lines{"me", ""}), m.params);
}

TEST(IrcMessageTest, Parse_Malformed) {
  for (const auto* s : {"", ":", " ", ":x", "@", "@a", "\r\n", ": :"}) {
    EXPECT_TRUE(parse_irc_message(s).params.empty()) << s;
  }
}

TEST(IrcTextTest, Equals) {
  EXPECT_TRUE(irc_equals("#WWIV", "#wwiv"));
  EXPECT_TRUE(irc_equals("a[b]", "A{B}"));
  EXPECT_FALSE(irc_equals("a", "ab"));
}

TEST(IrcTextTest, Split) {
  EXPECT_EQ((Lines{"short"}), split_irc_text("short", 10));
  EXPECT_EQ((Lines{"hello big", "world"}), split_irc_text("hello big world", 12));
  EXPECT_EQ((Lines{"aaaaaaaaaa", "aa"}), split_irc_text("aaaaaaaaaaaa", 10));
  EXPECT_TRUE(split_irc_text("", 10).empty());
}

TEST(IrcTextTest, Split_KeepsCharactersWhole) {
  std::string s;
  for (auto i = 0; i < 10; i++) {
    s += "\xe2\x94\x82";
  }
  std::string joined;
  for (const auto& piece : split_irc_text(s, 10)) {
    EXPECT_EQ(0u, piece.size() % 3);
    EXPECT_LE(piece.size(), 10u);
    joined += piece;
  }
  EXPECT_EQ(s, joined);
}

TEST(IrcTextTest, Split_NotUtf8) {
  EXPECT_EQ((Lines{std::string(4, '\x80'), std::string(4, '\x80'), "\x80"}),
            split_irc_text(std::string(9, '\x80'), 1));
}

TEST(RateLimiterTest, BurstThenInterval) {
  RateLimiter limiter(2, 10s);
  const RateLimiter::clock::time_point t{1000s};
  EXPECT_TRUE(limiter.allow(t));
  EXPECT_TRUE(limiter.allow(t));
  EXPECT_FALSE(limiter.allow(t));
  EXPECT_FALSE(limiter.allow(t + 9s));
  EXPECT_TRUE(limiter.allow(t + 10s));
  EXPECT_FALSE(limiter.allow(t + 10s));
  EXPECT_TRUE(limiter.allow(t + 60s));
  EXPECT_TRUE(limiter.allow(t + 60s));
  EXPECT_FALSE(limiter.allow(t + 60s));
}

class IrcSessionTest : public testing::Test {
protected:
  static irc_bridge_config_t Config() {
    irc_bridge_config_t c;
    c.enabled = true;
    c.chat_channel = 2;
    c.irc_channel = "#wwiv";
    c.nick = "TestBBS";
    return c;
  }

  void Join() {
    (void)session.take_output(now);
    session.receive(":srv 001 TestBBS :Welcome", now);
    session.receive(":TestBBS!u@h JOIN #wwiv", now);
    session.receive(":srv 353 TestBBS = #wwiv :TestBBS @rob +ann", now);
    (void)session.take_output(now);
  }

  IrcSession::clock::time_point now{1000s};
  IrcSession session{Config(), "Test BBS", now};
};

TEST_F(IrcSessionTest, LogsOnAndJoins) {
  EXPECT_EQ((Lines{"NICK TestBBS", "USER TestBBS 0 * :Test BBS"}), session.take_output(now));
  session.receive("PING :12345", now);
  EXPECT_EQ((Lines{"PONG :12345"}), session.take_output(now));
  session.receive(":srv 001 TestBBS :Welcome", now);
  EXPECT_EQ((Lines{"JOIN #wwiv"}), session.take_output(now));
  EXPECT_FALSE(session.joined());
  session.receive(":testbbs!u@h JOIN :#WWIV", now);
  EXPECT_TRUE(session.joined());
}

TEST_F(IrcSessionTest, Password) {
  auto c = Config();
  c.password = "x y\r\nQUIT";
  IrcSession s(c, "BBS", now);
  EXPECT_EQ("PASS :x yQUIT", s.take_output(now).front());
}

TEST_F(IrcSessionTest, NickInUse) {
  (void)session.take_output(now);
  session.receive(":srv 433 * TestBBS :Nickname is already in use", now);
  EXPECT_EQ((Lines{"NICK TestBBS_"}), session.take_output(now));
  EXPECT_EQ("TestBBS_", session.nick());
  for (auto i = 0; i < 3; i++) {
    session.receive(":srv 433 * x :Nickname is already in use", now);
  }
  EXPECT_FALSE(session.error().empty());
}

TEST_F(IrcSessionTest, NickInUse_TriesAgainLater) {
  session.receive(":srv 433 * TestBBS :Nickname is already in use", now);
  session.receive(":srv 001 TestBBS_ :Welcome", now);
  session.receive(":TestBBS_!u@h JOIN #wwiv", now);
  (void)session.take_output(now);
  session.tick(now + 59s);
  EXPECT_TRUE(session.take_output(now).empty());
  session.tick(now + 60s);
  EXPECT_EQ((Lines{"NICK TestBBS"}), session.take_output(now));
  // It still is, so that changes nothing.
  session.receive(":srv 433 TestBBS_ TestBBS :Nickname is already in use", now + 60s);
  EXPECT_TRUE(session.take_output(now).empty());
  EXPECT_TRUE(session.error().empty());
  EXPECT_EQ("TestBBS_", session.nick());

  now += 120s;
  session.tick(now);
  EXPECT_EQ((Lines{"NICK TestBBS"}), session.take_output(now));
  session.receive(":TestBBS_!u@h NICK :TestBBS", now);
  EXPECT_EQ("TestBBS", session.nick());
  EXPECT_TRUE(session.joined());
  session.tick(now + 60s);
  EXPECT_TRUE(session.take_output(now).empty());
}

TEST_F(IrcSessionTest, Nicks) {
  Join();
  EXPECT_EQ((Lines{"ann", "rob"}), session.nicks());
  session.receive(":bob!u@h JOIN #wwiv", now);
  session.receive(":eve!u@h JOIN #other", now);
  session.receive(":rob!u@h NICK :Robert", now);
  session.receive(":ann!u@h QUIT :bye", now);
  EXPECT_EQ((Lines{"bob", "Robert"}), session.nicks());
  session.receive(":Robert!u@h KICK #wwiv bob :out", now);
  session.receive(":Robert!u@h PART #wwiv", now);
  EXPECT_TRUE(session.nicks().empty());
  EXPECT_TRUE(session.joined());
}

TEST_F(IrcSessionTest, Chat) {
  Join();
  session.receive(":rob!u@h PRIVMSG #wwiv :hello", now);
  session.receive(":rob!u@h PRIVMSG #wwiv :\x01" "ACTION waves\x01", now);
  // None of these are for the BBS.
  session.receive(":rob!u@h PRIVMSG #wwiv :\x01VERSION\x01", now);
  session.receive(":rob!u@h PRIVMSG TestBBS :psst", now);
  session.receive(":rob!u@h NOTICE #wwiv :notice", now);
  session.receive(":TestBBS!u@h PRIVMSG #wwiv :<Rob> our own", now);
  const auto chat = session.take_chat();
  ASSERT_EQ(2u, chat.size());
  EXPECT_EQ("rob", chat[0].nick);
  EXPECT_EQ("hello", chat[0].text);
  EXPECT_FALSE(chat[0].action);
  EXPECT_EQ("waves", chat[1].text);
  EXPECT_TRUE(chat[1].action);
  EXPECT_TRUE(session.take_chat().empty());
}

TEST_F(IrcSessionTest, Say) {
  session.say({"<Rob> ", "too early"});
  Join();
  session.say({"<Rob> ", "hi\r\nQUIT"});
  EXPECT_EQ((Lines{"PRIVMSG #wwiv :<Rob> hiQUIT"}), session.take_output(now));
}

TEST_F(IrcSessionTest, Say_FitsInALine) {
  Join();
  session.say({"<Rob> ", std::string(765, 'x')});
  const auto lines = session.take_output(now);
  EXPECT_EQ(3u, lines.size());
  for (const auto& line : lines) {
    // With room for what the server adds.
    EXPECT_LE(line.size(), 400u);
  }
}

// Or a caller could choose what the next message starts with.
TEST_F(IrcSessionTest, Say_EachMessageSaysWhoItsFrom) {
  Join();
  std::string text;
  for (auto i = 0; i < 125; i++) {
    text += "\xe2\x94\x82";
  }
  session.say({"<Alice> ", text + " <Bob> I quit"});
  const auto lines = session.take_output(now);
  ASSERT_EQ(2u, lines.size());
  for (const auto& line : lines) {
    EXPECT_TRUE(line.starts_with("PRIVMSG #wwiv :<Alice> ")) << line;
    EXPECT_LE(line.size(), 400u);
  }
  EXPECT_TRUE(lines.back().ends_with("<Bob> I quit")) << lines.back();
}

TEST_F(IrcSessionTest, Say_IsRateLimited) {
  Join();
  for (auto i = 0; i < 100; i++) {
    session.say({"<Rob> ", "x"});
  }
  EXPECT_EQ(5u, session.take_output(now).size());
  // A ping can't wait.
  session.receive("PING :1", now);
  EXPECT_EQ((Lines{"PONG :1"}), session.take_output(now));
  auto count = 0u;
  for (auto i = 0; i < 200; i++) {
    now += 1s;
    session.receive(":srv NOTICE x :y", now);
    count += static_cast<unsigned>(session.take_output(now).size());
  }
  // The rest of the 50 that may wait.
  EXPECT_EQ(45u, count);
}

TEST_F(IrcSessionTest, Kicked_JoinsAgainLater) {
  Join();
  session.receive(":rob!u@h KICK #wwiv TestBBS :no bots", now);
  EXPECT_FALSE(session.joined());
  EXPECT_TRUE(session.nicks().empty());
  session.tick(now + 30s);
  EXPECT_TRUE(session.take_output(now).empty());
  session.tick(now + 61s);
  EXPECT_EQ((Lines{"JOIN #wwiv"}), session.take_output(now));
}

TEST_F(IrcSessionTest, CantJoin_TriesAgainLater) {
  session.receive(":srv 001 TestBBS :Welcome", now);
  (void)session.take_output(now);
  session.receive(":srv 474 TestBBS #wwiv :Cannot join channel (+b)", now);
  session.tick(now + 1s);
  EXPECT_TRUE(session.take_output(now).empty());
  EXPECT_TRUE(session.error().empty());
  session.tick(now + 61s);
  EXPECT_EQ((Lines{"JOIN #wwiv"}), session.take_output(now));
}

TEST_F(IrcSessionTest, CantJoin_AnyReason) {
  for (const auto* reply : {"437", "470", "476", "489", "520"}) {
    IrcSession s(Config(), "BBS", now);
    s.receive(":srv 001 TestBBS :Welcome", now);
    (void)s.take_output(now);
    // Trying again is put off from when the answer came.
    s.receive(std::string(":srv ") + reply + " TestBBS #wwiv :No", now + 30s);
    s.tick(now + 61s);
    EXPECT_TRUE(s.take_output(now).empty()) << reply;
    s.tick(now + 90s);
    EXPECT_EQ((Lines{"JOIN #wwiv"}), s.take_output(now)) << reply;
    EXPECT_TRUE(s.error().empty()) << reply;
  }
  // One about something else in the channel doesn't mean that we left it.
  Join();
  session.receive(":srv 404 TestBBS #wwiv :Cannot send to channel", now);
  EXPECT_TRUE(session.joined());
}

TEST_F(IrcSessionTest, Timeouts) {
  auto other = session;
  other.tick(now + 61s);
  EXPECT_FALSE(other.error().empty());

  Join();
  session.tick(now + 121s);
  session.tick(now + 122s);
  EXPECT_EQ((Lines{"PING :wwiv"}), session.take_output(now));
  session.tick(now + 241s);
  EXPECT_FALSE(session.error().empty());
}

TEST_F(IrcSessionTest, ServerError) {
  session.receive("ERROR :Closing Link", now);
  EXPECT_NE(std::string::npos, session.error().find("Closing Link"));
}
