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

namespace {
std::vector<std::string> ReattributeLines(const std::string& text, int line_length) {
  const WWIVParsedMessageText p(text + "\r\n");
  parsed_message_lines_style_t style{};
  style.line_length = line_length;
  style.reattribute_quotes = true;
  style.add_wrapping_marker = false;
  return p.to_lines(style);
}
} // namespace

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_WrappedParenIsNotQuote) {
  // A wrapped continuation that starts with a word ending in ')' must not be
  // treated as a quote prefix and repeated on the following lines.
  const std::string text =
      "The algorithm for broiling is estimating how long due to thickness. I made "
      "chops last evening; they were significantly thick so I did them 6 min each "
      "side. If they were slightly thinner I would have done 6\" and 5\". The key "
      "is the coating of basil because the chops stay moist this way. I nailed it "
      "and got much compliment (meaning I like it when you cook). Anyhow, with a "
      "nice salad, half a sweet potato and steamed string beans.... an easy to put "
      "together meal with minimal work actually. Oh yeah, I'm a Baltimoreon so "
      "sauerkraut goes with this meal (good probiotics). As we are getting older, "
      "we try to calculate protein intake daily. I've done this all along and "
      "explained it to my wife to prevent muscle loss. She's now a convert.";
  const auto lines = ReattributeLines(text, 72);
  EXPECT_THAT(
      lines, ElementsAre("The algorithm for broiling is estimating how long due to thickness. I",
                         "made chops last evening; they were significantly thick so I did them 6",
                         "min each side. If they were slightly thinner I would have done 6\" and",
                         "5\". The key is the coating of basil because the chops stay moist this",
                         "way. I nailed it and got much compliment (meaning I like it when you",
                         "cook). Anyhow, with a nice salad, half a sweet potato and steamed string",
                         "beans.... an easy to put together meal with minimal work actually. Oh",
                         "yeah, I'm a Baltimoreon so sauerkraut goes with this meal (good",
                         "probiotics). As we are getting older, we try to calculate protein intake",
                         "daily. I've done this all along and explained it to my wife to prevent",
                         "muscle loss. She's now a convert."))
      << JoinStrings(lines, "\n");
}

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_ParenAndBracketProseIsNotQuote) {
  // Words ending in ')' or ']', parentheticals, bracketed tags, and numbered
  // list items at the start of a line are not quote prefixes.
  auto lines = ReattributeLines(
      "cook). Anyhow, with a nice salad, half a sweet potato and steamed string "
      "beans.... an easy to put together meal with minimal work actually. Oh yeah.",
      72);
  EXPECT_THAT(
      lines,
      ElementsAre("cook). Anyhow, with a nice salad, half a sweet potato and steamed string",
                  "beans.... an easy to put together meal with minimal work actually. Oh", "yeah."))
      << JoinStrings(lines, "\n");

  lines = ReattributeLines(
      "(foo) parenthetical that is long and goes on and on and on and on and on and on and on", 40);
  EXPECT_THAT(lines, ElementsAre("(foo) parenthetical that is long and",
                                 "goes on and on and on and on and on and", "on and on"))
      << JoinStrings(lines, "\n");

  lines = ReattributeLines(
      "[stuff] bracketed that is long and goes on and on and on and on and on and on and on", 40);
  EXPECT_THAT(lines, ElementsAre("[stuff] bracketed that is long and goes",
                                 "on and on and on and on and on and on", "and on"))
      << JoinStrings(lines, "\n");

  lines = ReattributeLines(
      "1) First item in a numbered list that is long and goes on and on and on and on and on "
      "and on and on",
      40);
  EXPECT_THAT(lines, ElementsAre("1) First item in a numbered list that is",
                                 "long and goes on and on and on and on", "and on and on and on"))
      << JoinStrings(lines, "\n");
}

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_KeepsRealQuotePrefixes) {
  auto lines = ReattributeLines(
      "> This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  EXPECT_THAT(lines, ElementsAre("> This is a long quoted line of text",
                                 "> that goes on and on and on and should",
                                 "> be reattributed on each wrapped", "> continuation line here."))
      << JoinStrings(lines, "\n");

  lines = ReattributeLines(
      "FR> This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  EXPECT_THAT(lines, ElementsAre("FR> This is a long quoted line of text",
                                 "FR> that goes on and on and on and",
                                 "FR> should be reattributed on each",
                                 "FR> wrapped continuation line here."))
      << JoinStrings(lines, "\n");

  // Leading spaces before a quoted line are removed, as before.
  lines = ReattributeLines(
      " J> This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  EXPECT_THAT(lines,
              ElementsAre("J> This is a long quoted line of text",
                          "J> that goes on and on and on and should",
                          "J> be reattributed on each wrapped", "J> continuation line here."))
      << JoinStrings(lines, "\n");

  // Nested quotes keep the existing behavior of re-attributing the first '>'.
  lines = ReattributeLines(
      ">> nested quote that is long and goes on and on and on and on and on and on and on "
      "and on and on and on",
      40);
  EXPECT_THAT(lines,
              ElementsAre(">> nested quote that is long and goes on",
                          "> and on and on and on and on and on and", "> on and on and on and on"))
      << JoinStrings(lines, "\n");

  // ')' and ']' quote styles are still recognized when followed by a space.
  lines = ReattributeLines(
      "FR) paren quoted line that is long and goes on and on and on and on and on and on "
      "and on and on",
      40);
  EXPECT_THAT(lines,
              ElementsAre("FR) paren quoted line that is long and",
                          "FR) goes on and on and on and on and on", "FR) and on and on and on"))
      << JoinStrings(lines, "\n");

  lines = ReattributeLines(
      "FR] bracket quoted line that is long and goes on and on and on and on and on and on "
      "and on and on",
      40);
  EXPECT_THAT(lines,
              ElementsAre("FR] bracket quoted line that is long and",
                          "FR] goes on and on and on and on and on", "FR] and on and on and on"))
      << JoinStrings(lines, "\n");

  // A quoted line whose text starts with a word ending in ')' keeps its own prefix.
  lines = ReattributeLines(
      "J>cook) quoted text that is long and goes on and on and on and on and on and on", 30);
  EXPECT_THAT(lines, ElementsAre("J>cook) quoted text that is", "J> long and goes on and on and",
                                 "J> on and on and on and on"))
      << JoinStrings(lines, "\n");

  // WWIV color-coded quote prefix.
  lines = ReattributeLines(
      "\x03"
      "1R\x03"
      "7> \x03"
      "5Oh, in wwiv.ini back in 5.2 or 5.3, I Changed the defaults for the temp\x03"
      "0",
      40);
  EXPECT_THAT(lines, ElementsAre("\x03"
                                 "1R\x03"
                                 "7> \x03"
                                 "5Oh, in wwiv.ini back in 5.2 or",
                                 "\x03"
                                 "1R\x03"
                                 "7> \x03"
                                 "55.3, I Changed the defaults for",
                                 "\x03"
                                 "1R\x03"
                                 "7> \x03"
                                 "5the temp\x03"
                                 "0"))
      << JoinStrings(lines, "\n");
}

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_LongerAndDigitInitials) {
  // WWIV builds quote initials from the first character of each word in the
  // name, so "John Q Public" quotes as JQP> and "Sysop 1" quotes as S1>.
  auto lines = ReattributeLines(
      "JQP> This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  EXPECT_THAT(lines, ElementsAre("JQP> This is a long quoted line of text",
                                 "JQP> that goes on and on and on and",
                                 "JQP> should be reattributed on each",
                                 "JQP> wrapped continuation line here."))
      << JoinStrings(lines, "\n");

  lines = ReattributeLines(
      "S1> This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  EXPECT_THAT(lines, ElementsAre("S1> This is a long quoted line of text",
                                 "S1> that goes on and on and on and",
                                 "S1> should be reattributed on each",
                                 "S1> wrapped continuation line here."))
      << JoinStrings(lines, "\n");

  // Four initials is the limit for '>'.
  lines = ReattributeLines(
      "JQPR> This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  EXPECT_THAT(lines, ElementsAre("JQPR> This is a long quoted line of text",
                                 "JQPR> that goes on and on and on and",
                                 "JQPR> should be reattributed on each",
                                 "JQPR> wrapped continuation line here."))
      << JoinStrings(lines, "\n");

  // Non-ASCII initials (bytes >= 0x80) are accepted before '>'.
  lines = ReattributeLines(
      "\xC9\xD1> This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  EXPECT_THAT(lines, ElementsAre("\xC9\xD1> This is a long quoted line of text",
                                 "\xC9\xD1> that goes on and on and on and",
                                 "\xC9\xD1> should be reattributed on each",
                                 "\xC9\xD1> wrapped continuation line here."))
      << JoinStrings(lines, "\n");

  // Color-coded JQP> prefix, as WWIV writes it.
  lines = ReattributeLines(
      "\x03"
      "1JQP\x03"
      "7> \x03"
      "5This is a long quoted line of text that goes on and on and on and on",
      40);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  for (size_t i = 1; i < lines.size(); i++) {
    EXPECT_THAT(lines[i], StartsWith("\x03"
                                     "1JQP\x03"
                                     "7> "))
        << JoinStrings(lines, "\n");
  }
}

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_ArrowsAndMarkupAreNotQuote) {
  // Arrows, markup tags, and more than four initials before '>' are not
  // quote prefixes, so nothing is repeated on the wrapped lines.
  for (const auto* prefix : {"-->", "<-->", "<b>", "JQPRS>"}) {
    const std::string text =
        std::string(prefix) +
        " This line is long and goes on and on and on and on and on and on and on and on "
        "and on and on and on and on and on and on and on and on and on and on.";
    const auto lines = ReattributeLines(text, 40);
    ASSERT_GE(lines.size(), 2u) << prefix << ": " << JoinStrings(lines, "\n");
    EXPECT_EQ(lines[0], text.substr(0, lines[0].size())) << prefix;
    for (size_t i = 1; i < lines.size(); i++) {
      EXPECT_THAT(lines[i], Not(StartsWith(prefix))) << prefix << ": " << JoinStrings(lines, "\n");
      EXPECT_NE(text.find(lines[i]), std::string::npos)
          << prefix << ": " << JoinStrings(lines, "\n");
    }
  }

  // The stricter ')' and ']' rule is unchanged: digits are not initials there.
  for (const auto* prefix : {"S1)", "S1]", "JQP)", "JQP]"}) {
    const std::string text =
        std::string(prefix) +
        " This line is long and goes on and on and on and on and on and on and on and on "
        "and on and on and on and on and on and on and on and on and on and on.";
    const auto lines = ReattributeLines(text, 40);
    ASSERT_GE(lines.size(), 2u) << prefix << ": " << JoinStrings(lines, "\n");
    for (size_t i = 1; i < lines.size(); i++) {
      EXPECT_THAT(lines[i], Not(StartsWith(prefix))) << prefix << ": " << JoinStrings(lines, "\n");
    }
  }
}

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_MidLineMarkersAreNotQuote) {
  // A '>' or ')' after a word near the start of a line is not a quote prefix;
  // words before the marker are not skipped.
  auto lines = ReattributeLines(
      "x > 5 and y < 10 and z > 20 and a > 30 and b > 40 and c > 50 and d > 60 are all "
      "comparisons that should stay plain text when wrapped.",
      40);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  for (size_t i = 1; i < lines.size(); i++) {
    EXPECT_NE(lines[i].front(), '>') << JoinStrings(lines, "\n");
  }

  lines = ReattributeLines(
      "We saw DM) and told him about the issue which was very long and goes on and on and "
      "on and on and on and on and on.",
      40);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  for (size_t i = 1; i < lines.size(); i++) {
    EXPECT_THAT(lines[i], Not(StartsWith("DM)"))) << JoinStrings(lines, "\n");
  }

  // Bare ')' or ']' with no initials is not a quote prefix.
  lines = ReattributeLines(
      ") and furthermore the remainder of this thought continues across several lines of "
      "text that wrap.",
      40);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  for (size_t i = 1; i < lines.size(); i++) {
    EXPECT_NE(lines[i].front(), ')') << JoinStrings(lines, "\n");
  }

  lines = ReattributeLines(
      "] and furthermore the remainder of this thought continues across several lines of "
      "text that wrap.",
      40);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  for (size_t i = 1; i < lines.size(); i++) {
    EXPECT_NE(lines[i].front(), ']') << JoinStrings(lines, "\n");
  }
}

TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_LeadingSpacesBeforeBareMarker) {
  // "  > quoted" is a quote; leading spaces are removed, as before.
  const auto lines = ReattributeLines(
      "  > This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  EXPECT_THAT(lines, ElementsAre("> This is a long quoted line of text",
                                 "> that goes on and on and on and should",
                                 "> be reattributed on each wrapped", "> continuation line here."))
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

// Review: an indented quote that keeps its pipe color codes, such as
// " |11WvV|09>", has its '>' past index 9 because of the leading space, but
// it is still a quote, so wrapped lines repeat the prefix.
TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_IndentedColoredPrefix) {
  const auto lines = ReattributeLines(
      " |11WvV|09> |10This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  for (size_t i = 1; i < lines.size(); i++) {
    EXPECT_THAT(lines[i], HasSubstr("|11WvV|09>")) << JoinStrings(lines, "\n");
  }
}

// Two leading spaces before a colored prefix are still skipped.
TEST(WWIVParsedMessageTest, ToLines_ReattributeQuote_TwoSpacesBeforeColoredPrefix) {
  const auto lines = ReattributeLines(
      "  |11WvV|09> This is a long quoted line of text that goes on and on and on and should be "
      "reattributed on each wrapped continuation line here.",
      40);
  ASSERT_GE(lines.size(), 2u) << JoinStrings(lines, "\n");
  for (size_t i = 1; i < lines.size(); i++) {
    EXPECT_THAT(lines[i], HasSubstr("|11WvV|09>")) << JoinStrings(lines, "\n");
  }
}
