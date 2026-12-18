/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2014-2022, WWIV Software Services               */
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
#include "gmock/gmock.h"

#include "bbs/msgbase1.h"
#include "core/datetime.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "local_io/keycodes.h"
#include "sdk/msgapi/parsed_message.h"

using namespace testing;
using namespace wwiv::core;
using namespace wwiv::local::io;
using namespace wwiv::strings;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::sdk::msgapi;

class ParsedMessageTest : public ::testing::Test {
protected:
  ParsedMessageTest()
    : ca("\001"),
      cd("\004"),
      cz(std::string(1, static_cast<char>(CZ))) {}

  void SetUp() override {
    expected_list_.emplace_back("Title");
    expected_list_.push_back(daten_to_wwivnet_time(daten_t_now()));
    expected_list_.push_back(ca + "PID");
    expected_list_.push_back(ca + "MSGID 1234");
    expected_list_.push_back(ca + "TZUTC");
    expected_list_.emplace_back("Line of text");

    expected_list_new_msgid_.emplace_back("Title");
    expected_list_new_msgid_.push_back(daten_to_wwivnet_time(daten_t_now()));
    expected_list_new_msgid_.push_back(ca + "PID");
    expected_list_new_msgid_.push_back(ca + "MSGID 5678");
    expected_list_new_msgid_.push_back(ca + "TZUTC");
    expected_list_new_msgid_.emplace_back("Line of text");


    expected_list_wwiv_.emplace_back("Title");
    expected_list_wwiv_.push_back(daten_to_wwivnet_time(daten_t_now()));
    expected_list_wwiv_.push_back(cd + "0PID");
    expected_list_wwiv_.push_back(cd + "0MSGID 1234");
    expected_list_wwiv_.push_back(cd + "0TZUTC");
    expected_list_wwiv_.emplace_back("Line of text");
  }

  std::string expected_string_ftn_format(size_t pos, const std::string& val) {
    insert_at(expected_list_, pos, val);
    return JoinStrings(expected_list_, "\r") + cz;
  }

  std::string expected_string_new_msgid_ftn_format(size_t pos, const std::string& val) {
    insert_at(expected_list_new_msgid_, pos, val);
    return JoinStrings(expected_list_new_msgid_, "\r") + cz;
  }

  std::string expected_string_wwiv(size_t pos, const std::string& val) {
    insert_at(expected_list_wwiv_, pos, val);
    return JoinStrings(expected_list_wwiv_, "\r\n") + cz;
  }

  void TearDown() override {
    expected_list_.clear();
    expected_list_wwiv_.clear();
  }

  std::string ca;
  std::string cd;
  std::string cz;

  std::vector<std::string> expected_list_;
  std::vector<std::string> expected_list_new_msgid_;
  std::vector<std::string> expected_list_wwiv_;
};

TEST_F(ParsedMessageTest, AfterMsgID) {
  const auto kReply = ca + "REPLY";
  FTNParsedMessageText p(JoinStrings(expected_list_, "\r"));
  p.add_control_line_after("MSGID", "REPLY");
  const auto actual_string = p.to_string();

  EXPECT_EQ(expected_string_ftn_format(4, kReply), actual_string);
}

TEST_F(ParsedMessageTest, AddReplyAndReplaceMsgID) {
  const auto kReply = ca + "REPLY";
  FTNParsedMessageText p(JoinStrings(expected_list_, "\r"));
  const auto kNewMsgId = ca + "MSGID 5678";
  p.add_control_line_after("MSGID", "MSGID 5678");
  // Remove original msgid
  p.remove_control_line("MSGID");
  p.add_control_line_after("MSGID", "REPLY");
  const auto actual_string = p.to_string();

  EXPECT_EQ(expected_string_new_msgid_ftn_format(4, kReply), actual_string);
}

TEST_F(ParsedMessageTest, AfterMsgID_WWIVControlLines) {
  const auto kReply = cd + "0REPLY";
  WWIVParsedMessageText p(JoinStrings(expected_list_wwiv_, "\r\n"));
  p.add_control_line_after("MSGID", "REPLY");
  const auto actual_string = p.to_string();

  EXPECT_EQ(expected_string_wwiv(4, kReply), actual_string);
}

TEST_F(ParsedMessageTest, AtEndOfControlLines) {
  const auto kControlLineWithControlChar = ca + "DUDE";
  const std::string kControlLine = "DUDE";
  FTNParsedMessageText p(JoinStrings(expected_list_, "\r"));
  p.add_control_line(kControlLine);
  const auto actual_string = p.to_string();

  EXPECT_EQ(expected_string_ftn_format(5, kControlLineWithControlChar), actual_string);
}

TEST_F(ParsedMessageTest, AtEndOfControlLines_WWIVControlLines) {
  const std::string kControlLine = "DUDE";
  const auto kControlLineWithControlChar = cd + "0DUDE";
  WWIVParsedMessageText p(JoinStrings(expected_list_wwiv_, "\r\n"));
  p.add_control_line(kControlLine);
  const auto actual_string = p.to_string();

  EXPECT_EQ(expected_string_wwiv(5, kControlLineWithControlChar), actual_string);
}

TEST(WWIVParsedMessageTest, ToString_StaysSingleLine) {
  const std::string cz(1, static_cast<char>(CZ));
  const std::string text = "This is a long line and this is a long line and this is a long line and this too is a long line and this too is a long line";

  const WWIVParsedMessageText p(text);
  EXPECT_EQ(StrCat(text, "\r\n", cz), p.to_string());
}

TEST(WWIVParsedMessageTest, ToString_SplitLineWithContinuations) {
  const std::string cz(1, static_cast<char>(CZ));
  const std::string text = "This is a long line and this is a long line and this is a long line and this\x1\r\n too is a long line and this too is a long line";
  const std::string expected = "This is a long line and this is a long line and this is a long line and this too is a long line and this too is a long line";

  const WWIVParsedMessageText p(text);
  EXPECT_EQ(StrCat(expected, "\r\n", cz), p.to_string());
}

TEST(WWIVParsedMessageTest, ToLines_Smoke) {
  const std::string cz(1, static_cast<char>(CZ));
  const std::string text = 
    "This is a long line and this is a long line and this is a long line and this\x1\r\n too is a long line and this too is a long line";

  const WWIVParsedMessageText p(text);
  parsed_message_lines_style_t style{};
  style.line_length = 40;
  const auto lines = p.to_lines(style);
  EXPECT_EQ(4u, lines.size());
  EXPECT_EQ("This is a long line and this is a long\x1|"
            "line and this is a long line and this\x1|"
            "too is a long line and this too is a\x1|"
            "long line|",
            JoinStrings(lines, "|"));
}

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote) {
  const std::string cz(1, static_cast<char>(CZ));
  const std::string text =     "RF> This is a long line of text\r\nRF> xxxx of the text";
  const std::string expected = "RF> This is a long\x1|RF> line of text|RF> xxxx of the text|";

  const WWIVParsedMessageText p(text);
  parsed_message_lines_style_t style{};
  style.line_length = 20;
  style.reattribute_quotes = true;
  const auto lines = p.to_lines(style);
  EXPECT_EQ(3u, lines.size());
  EXPECT_EQ(expected,
            JoinStrings(lines, "|"));
}

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_ContinuesBodyColor) {
  // A WWIV-style quote line uses color 1 for the initials, color 7 for '>',
  // and color 5 for the body.  When that line wraps, the continuation must
  // get the body color after the reattributed prefix.  Otherwise FSED (and
  // any per-line renderer) draws the continuation in color 7.
  const std::string text =
      "\x03"
      "1R\x03"
      "7> \x03"
      "5Oh, in wwiv.ini back in 5.2 or 5.3, I Changed the defaults for the temp\x03"
      "0\r\n";
  const WWIVParsedMessageText p(text);
  parsed_message_lines_style_t style{};
  style.line_length = 40;
  style.reattribute_quotes = true;
  style.add_wrapping_marker = false;
  const auto lines = p.to_lines(style);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  EXPECT_THAT(lines[0], StartsWith("\x03"
                                   "1R\x03"
                                   "7> \x03"
                                   "5"))
      << JoinStrings(lines, "\n");
  EXPECT_THAT(lines[1], StartsWith("\x03"
                                   "1R\x03"
                                   "7> \x03"
                                   "5"))
      << JoinStrings(lines, "\n");
}

TEST(WWIVParsedMessageTest, ToLines_Wrap_ContinuesMidLineColor) {
  // A long line that switches to color 2 must start the wrapped remainder
  // in color 2, not the default color 0.
  const std::string text =
      std::string("Start default then \x03") + "2" +
      "RED TEXT THAT GOES ON AND ON AND ON AND ON AND ON AND ON AND ON AND ON end\r\n";
  const WWIVParsedMessageText p(text);
  parsed_message_lines_style_t style{};
  style.line_length = 40;
  style.reattribute_quotes = true;
  style.add_wrapping_marker = false;
  const auto lines = p.to_lines(style);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  EXPECT_THAT(lines[1], StartsWith("\x03"
                                   "2"))
      << JoinStrings(lines, "\n");
}

TEST(WWIVParsedMessageTest, ToLines_Hang) {
  const std::string cz(1, static_cast<char>(CZ));
  //TextFile f(R"(U:\wwiv\gfiles\message-from-jim-killed-quoting.txt)", "rt");
  //auto text = f.ReadFileIntoString();
  std::string raw_text =R"(Re: WWIV Chat Sunday December 12th
Jimmy Mac #1 @707
Mon Dec  7 22:52:26 2020
0R 53 - 12/07/20 23:21:22 wwivnet ->513
0R 38RC6 - 12/07/20 18:06:42 WWIVnet ->1
0R 38RC6 - 12/07/20 18:06:41 WWIVnet ->1
0R 53 - 12/07/20 14:53:59 WWIVnet ->707
RE: Re: WWIV Chat Sunday December 12th
BY: Rushfan #1 @513

0PID: WWIV 5.6.0.3359

1R7> 5Oh, in wwiv.ini back in 5.2 or 5.3, I Changed the defaults for the temp0
1R7> 5and batch directory (it shouldn't impact your use).  You may want to0
1R7> 5change it, it's easier for scripting.  Here's what it is now:0
1R7> 0
1R7> 5;=======================================================================0
1R7> 5=====0
1R7> 5;                        TEMPORARY DIRECTORY SETTING0
1R7> 5;=======================================================================0
1R7> 5=====0
1R7> 5NUM_INSTANCES        = 80
1R7> 5TEMP_DIRECTORY       = e/%n/temp0
1R7> 5BATCH_DIRECTORY      = e/%n/batch0
1R7> 0
1R7> 5The e is for ephemeral, and it makes it handle to just rmdir /s/q e to0
1R7> 5clean everything up.0
1R7> 0

oh!  D'Oh! I'm still using my wwiv.ini from 4.3!  I'll need to review the new 
one to see what else needs updating. So, do the same %x options apply in 
chainedit? Will changing wwiv.ini impact the games requiring changes?

J..

1
226<-->     The Blood Stone BBS - Telnet & HTTP www.bsbbs.com      <-->
326 \/        WWIVnet Node 1@707 - Sonoma County California         \/
4
5


  )";
  auto raw_lines = SplitString(raw_text, "\n");
  auto text = JoinStrings(raw_lines, "\r\n");
  const std::string expected = "X";

  WWIVParsedMessageText p(text);
  parsed_message_lines_style_t style{};
  style.line_length = 72;
  style.ctrl_lines = msgapi::control_lines_t::no_control_lines;
  style.add_wrapping_marker = false;
  // experimental
  style.reattribute_quotes = true;
  const auto lines = p.to_lines(style);
  EXPECT_EQ(34u, lines.size()) << JoinStrings(lines, "\n");
}



TEST(WWIVParsedMessageTest, ToLines_B1498) {
  const std::string cz(1, static_cast<char>(CZ));
  std::string text =
      R"(The majority of the storm was here in MD on Thursday night into Friday.  We[^A]
went from 57 degrees at 1am Friday morning to 3 degrees Saturday morning.  Very[^A]
high wind gusts and lots of rain, that changed to ice/snow for a bit, but[^A]
didn't accumulate to anything.)";

  const std::string expected = "RF> This is a long\x1|RF> line of text|RF> xxxx of the text|";
  StringReplace(&text, "\n", "\r\n");
  StringReplace(&text, "[^A]", "\x01");
  const WWIVParsedMessageText p(text);
  parsed_message_lines_style_t style{};
  style.line_length = 79;
  style.ctrl_lines = control_lines_t::control_lines;
  style.add_wrapping_marker = false;
  const auto lines = p.to_lines(style);
  EXPECT_EQ(4u, lines.size());
  EXPECT_THAT(lines[0],
              Eq("The majority of the storm was here in MD on Thursday night into Friday.  We"))
      << JoinStrings(lines, "\n");
  EXPECT_THAT(lines[1],
              Eq("went from 57 degrees at 1am Friday morning to 3 degrees Saturday morning.  Very"))
      << JoinStrings(lines, "\n");
  EXPECT_THAT(lines[2],
              Eq("high wind gusts and lots of rain, that changed to ice/snow for a bit, but"))
      << JoinStrings(lines, "\n");
  EXPECT_THAT(lines[3], Eq("didn't accumulate to anything.")) << JoinStrings(lines, "\n");
}

TEST(WWIVParsedMessageTest, ToLines_B1498_120) {
  const std::string cz(1, static_cast<char>(CZ));
  std::string text =
      R"(The majority of the storm was here in MD on Thursday night into Friday.  We[^A]
went from 57 degrees at 1am Friday morning to 3 degrees Saturday morning.  Very[^A]
high wind gusts and lots of rain, that changed to ice/snow for a bit, but[^A]
didn't accumulate to anything.)";

  const std::string expected = "RF> This is a long\x1|RF> line of text|RF> xxxx of the text|";
  StringReplace(&text, "\n", "\r\n");
  StringReplace(&text, "[^A]", "\x01");
  const WWIVParsedMessageText p(text);
  parsed_message_lines_style_t style{};
  style.line_length = 119;
  style.ctrl_lines = control_lines_t::control_lines;
  style.add_wrapping_marker = false;
  const auto lines = p.to_lines(style);
  EXPECT_EQ(3u, lines.size());
  EXPECT_THAT(lines[0], Eq("The majority of the storm was here in MD on Thursday night into "
                           "Friday.  We went from 57 degrees at 1am Friday morning"))
      << JoinStrings(lines, "\n");
  EXPECT_THAT(lines[1], Eq("to 3 degrees Saturday morning.  Very high wind gusts and lots of rain, "
                           "that changed to ice/snow for a bit, but didn't"))
      << JoinStrings(lines, "\n");
  EXPECT_THAT(lines[2], Eq("accumulate to anything.")) << JoinStrings(lines, "\n");




}
// In WWIV text a "\n" that doesn't follow a "\r" (Unix line endings) ends a
// line; the "\n" of "\r\n" doesn't add one.
TEST(WWIVParsedMessageTest, ToLines_LoneLineFeedEndsLine) {
  const WWIVParsedMessageText p("one\r\ntwo\nthree\rfour\n\nsix\r\n");
  parsed_message_lines_style_t style{};
  style.ctrl_lines = control_lines_t::control_lines;
  style.add_wrapping_marker = false;
  EXPECT_THAT(p.to_lines(style), ElementsAre("one", "two", "three", "four", "", "six"));
}

// "\n\r" ends one line, like "\r\n", not two.
TEST(WWIVParsedMessageTest, ToLines_LineFeedCarriageReturnEndsOneLine) {
  const WWIVParsedMessageText p("one\n\rtwo\n\r\n\rfour\n\r");
  parsed_message_lines_style_t style{};
  style.ctrl_lines = control_lines_t::control_lines;
  style.add_wrapping_marker = false;
  EXPECT_THAT(p.to_lines(style), ElementsAre("one", "two", "", "four"));
}

// FTN text ignores linefeeds (FTS-0001), so they don't end lines.
TEST(FTNParsedMessageTest, ToLines_LineFeedsIgnored) {
  const FTNParsedMessageText p("one\ntwo\rthree\r");
  parsed_message_lines_style_t style{};
  style.ctrl_lines = control_lines_t::control_lines;
  style.add_wrapping_marker = false;
  EXPECT_THAT(p.to_lines(style), ElementsAre("onetwo", "three"));
}

// FSED can soft-wrap after an in-word hyphen ("a well-" / "known"). The
// reader joins the pieces back into "well-known" without a space.
TEST(WWIVParsedMessageTest, SoftWrap_HyphenWrapJoinsWithoutSpace) {
  EXPECT_THAT(split_wwiv_style_message_text("a well-\x03\x06\x01\r\nknown fact\r\n\x1a", true),
              ElementsAre("a well-known fact"));
  // Through the reader's to_lines() as well.
  const WWIVParsedMessageText p("a well-\x03\x06\x01\r\nknown fact\r\n\x1a");
  parsed_message_lines_style_t style{};
  style.line_length = 79;
  style.add_wrapping_marker = false;
  EXPECT_THAT(p.to_lines(style), ElementsAre("a well-known fact"));
}

// Several soft-wrapped pieces in a row, and a hyphen wrap in the middle.
TEST(WWIVParsedMessageTest, SoftWrap_HyphenWrapChain) {
  EXPECT_THAT(
      split_wwiv_style_message_text("an end-to-\x03\x06\x01\r\nend\x01\r\ntest of\x01\r\nlines\r\n", true),
      ElementsAre("an end-to-end test of lines"));
}

// A spaced dash ("hello -") is not an in-word hyphen, so the space comes back.
TEST(WWIVParsedMessageTest, SoftWrap_SpacedDashKeepsSpace) {
  EXPECT_THAT(split_wwiv_style_message_text("hello -\x01\r\nworld\r\n", true),
              ElementsAre("hello - world"));
}

// #1498: a character wrap with no space on either side still gets its space.
TEST(WWIVParsedMessageTest, SoftWrap_CharacterWrapKeepsSpace) {
  EXPECT_THAT(split_wwiv_style_message_text("hello\x01\r\nworld\r\n", true),
              ElementsAre("hello world"));
}

// Double hyphens are not treated as a hyphen wrap.
TEST(WWIVParsedMessageTest, SoftWrap_DoubleHyphenKeepsSpace) {
  EXPECT_THAT(split_wwiv_style_message_text("word--\x01\r\nword\r\n", true),
              ElementsAre("word-- word"));
  EXPECT_THAT(split_wwiv_style_message_text("a well-\x01\r\n-known\r\n", true),
              ElementsAre("a well- -known"));
}

// Heart color codes around the break do not hide the hyphen: FSED ends a
// colored line with ^C0, and the continuation may start with a color code.
TEST(WWIVParsedMessageTest, SoftWrap_HyphenWrapWithHeartCodes) {
  EXPECT_THAT(split_wwiv_style_message_text("\x03"
                                            "1a well-\x03"
                                            "0\x03\x06\x01\r\n\x03"
                                            "1known\x03"
                                            "0\r\n",
                                            true),
              ElementsAre("\x03"
                          "1a well-\x03"
                          "0\x03"
                          "1known\x03"
                          "0"));
}

// A line that is only the soft-wrap marker leaves an empty piece; joining it
// must not read the first character of an empty string.
TEST(WWIVParsedMessageTest, SoftWrap_BareMarkerLines) {
  EXPECT_THAT(split_wwiv_style_message_text("line1\x01\r\n\x01\r\nline2\r\n", true),
              ElementsAre("line1 line2"));
  // A bare marker in the middle of a soft-wrapped run.
  EXPECT_THAT(split_wwiv_style_message_text("well-\x01\r\n\x01\r\nknown\r\n", true),
              ElementsAre("well- known"));
  EXPECT_THAT(split_wwiv_style_message_text("\x01\r\n\x01\r\nline2\r\n", true),
              ElementsAre("line2"));
}

// Review point 2: older posts saved without the trailing space (#1498 form)
// and wrapped after a word ending in a hyphen still get their space back.
TEST(WWIVParsedMessageTest, SoftWrap_OldHyphenEndedLineKeepsSpace) {
  EXPECT_THAT(split_wwiv_style_message_text("both pre-\x01\r\nand post-war\r\n", true),
              ElementsAre("both pre- and post-war"));
  EXPECT_THAT(split_wwiv_style_message_text("a well-\x01\r\nknown\r\n", true),
              ElementsAre("a well- known"));
}

// Review points 1 and 2: only a line saved with the hyphen-wrap mark (^C^F
// before the ^A) joins without a space, and the mark is removed.
TEST(WWIVParsedMessageTest, SoftWrap_HyphenMarkJoinsWithoutSpace) {
  EXPECT_THAT(split_wwiv_style_message_text("a well-\x03\x06\x01\r\nknown\r\n", true),
              ElementsAre("a well-known"));
  // Even after the hyphen itself was edited away before saving.
  EXPECT_THAT(split_wwiv_style_message_text("a well\x03\x06\x01\r\nknown\r\n", true),
              ElementsAre("a wellknown"));
  // LF endings (lf_ends_line false) too.
  EXPECT_THAT(split_wwiv_style_message_text("a well-\x03\x06\x01\rknown\r", false),
              ElementsAre("a well-known"));
}

// A mark on the last line of a soft-wrapped run is removed as well.
TEST(WWIVParsedMessageTest, SoftWrap_HyphenMarkOnRunEndRemoved) {
  const auto lines = split_wwiv_style_message_text("hello\x01\r\nwell-\x03\x06\x01\r\nknown\r\n", true);
  ASSERT_EQ(1u, lines.size());
  EXPECT_EQ("hello well-known", lines.front());
  EXPECT_EQ(std::string::npos, lines.front().find('\x06'));
}

// Colored hyphen wrap: the mark follows the ^C0 reset.
TEST(WWIVParsedMessageTest, SoftWrap_HyphenMarkWithHeartCodes) {
  EXPECT_THAT(split_wwiv_style_message_text("\x03" "1a well-\x03" "0\x03\x06\x01\r\n\x03" "1known\x03" "0\r\n", true),
              ElementsAre("\x03" "1a well-\x03" "0\x03" "1known\x03" "0"));
}
