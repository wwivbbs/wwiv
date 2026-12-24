/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2020-2022, WWIV Software Services               */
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
#include "bbs/bbs_helper.h"
#include "core/stl.h"
#include "fsed/common.h"
#include "fsed/commands.h"
#include "fsed/model.h"
#include "fsed/view_rows.h"
#include "fsed/newline.h"
#include "local_io/keycodes.h"

#include "gtest/gtest.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

using namespace wwiv::stl;

class FakeView : public wwiv::fsed::editor_viewport_t {
public:
  // Inherited via editor_viewport_t
  [[nodiscard]] int max_view_lines() const override { return 10; }
  [[nodiscard]] int max_view_columns() const override { return 20; }
  [[nodiscard]] int top_line() const override { return top_line_; }
  void set_top_line(int l) override { top_line_ = l; }
  void gotoxy(const wwiv::fsed::FsedModel& ed) override { 
    x_ = ed.cx;
    y_ = ed.cy;
  }

private:
  int top_line_{0};
  int x_{0};
  int y_{0};
};

class FsedModelWithViewTest : public ::testing::Test {
protected:
  FsedModelWithViewTest() { 
    view = std::make_shared<FakeView>();
    ed.set_view(view);
  }

  void add(const std::string& s) {
    for (const auto& c : s) {
      if (c == '\n') {
        ed.enter();
        continue;
      } 
      ed.add(c);
    }
  }

  void add_test_lines(int n) {
    for (int i = 0; i < n; i++) {
      add(fmt::format("Test-{}\n", i));
    }
  }

  wwiv::fsed::FsedModel ed{255};
  std::shared_ptr<FakeView> view;
};

TEST_F(FsedModelWithViewTest, AddSingle_Character) {
  ed.add('H');
  EXPECT_EQ(0, ed.cy);
  EXPECT_EQ(1, ed.cx);
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(1, wwiv::stl::ssize(ed));
}

TEST_F(FsedModelWithViewTest, AddSingleline) {
  const std::string line = "Hello World";
  add(line);
  EXPECT_EQ(0, ed.cy);
  EXPECT_EQ(ssize(line), ed.cx);
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(1, wwiv::stl::ssize(ed));
}

TEST_F(FsedModelWithViewTest, AddTwolines) {
  const std::string line = "Hello\nWorld";
  add(line);
  EXPECT_EQ(ssize(std::string("World")), ed.cx);
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(2, wwiv::stl::ssize(ed));
  EXPECT_EQ(1, ed.cy);
}

TEST(FsedCommandsTest, DeleteLineKeys) {
  const auto keys = wwiv::fsed::CreateDefaultEditModeKeyMap();
  EXPECT_EQ(wwiv::fsed::fsed_command_id::delete_line, keys.at(wwiv::local::io::CD));
  EXPECT_EQ(wwiv::fsed::fsed_command_id::delete_line, keys.at(wwiv::local::io::CY));
}

TEST_F(FsedModelWithViewTest, DeleteCurrentLine) {
  add("First\nMiddle\nLast");
  ed.cursor_up();
  ASSERT_TRUE(ed.delete_line());
  EXPECT_EQ((std::vector<std::string>{"First", "Last"}), ed.to_lines(false));
}

TEST_F(FsedModelWithViewTest, SixLines) {
  const std::string line = "Hello\nWorld\nThis\nIs\nA\nTest\n";
  add(line);
  EXPECT_EQ(6, ed.curli);
  EXPECT_EQ(7, wwiv::stl::ssize(ed));
  EXPECT_EQ(6, ed.cy);
}

TEST_F(FsedModelWithViewTest, PageUp_NoScroll) {
  const std::string line = "Hello\nWorld\nThis\nIs\nA\nTest\n";
  add(line);
  ed.cursor_pgup();
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(7, wwiv::stl::ssize(ed));
  EXPECT_EQ(0, ed.cy);
}

TEST_F(FsedModelWithViewTest, PageUp_Scroll) {
  add_test_lines(100);
  EXPECT_EQ(100, ed.curli);
  EXPECT_EQ(10, ed.cy);

  // Scroll up
  ed.cursor_pgup();
  EXPECT_EQ(0, ed.cy);
  EXPECT_EQ(90, ed.curli);
}

TEST_F(FsedModelWithViewTest, BackSpace_Color) {
  ed.curline().set_wwiv_color(2);
  add("a");
  // Still 2
  EXPECT_EQ(2, ed.curline().wwiv_color());
  ed.bs();
  // Still 2 after a backspace
  EXPECT_EQ(2, ed.curline().wwiv_color());
  ed.bs();
  // Now 0 since we went to the end.
  EXPECT_EQ(0, ed.curline().wwiv_color());
}


// Visible characters of a line, ignoring heart-color codes.
static std::string line_text(const wwiv::fsed::line_t& ln) {
  std::string out;
  for (const auto& c : ln.cells()) {
    out.push_back(c.ch);
  }
  return out;
}

// Join the visible text of every editor line (no WWIV wrap markers).
static std::string joined_text(const wwiv::fsed::FsedModel& ed) {
  std::string out;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    out.append(line_text(ed.line(i)));
  }
  return out;
}

// #1343: wrapping a long paragraph must insert a new line rather than
// writing into the text that already sits below the cursor.
TEST_F(FsedModelWithViewTest, WordWrap_DoesNotOverwriteLinesBelow) {
  ed.set_max_line_len(20);
  bool saw_invalidate_to_eof = false;
  ed.add_callback([&](wwiv::fsed::FsedModel& e, wwiv::fsed::editor_range_t r) {
    // Capture whether any redraw covered the lines that were shifted down.
    if (r.start.line == 0 && r.end.line == wwiv::stl::size_int(e) - 1) {
      saw_invalidate_to_eof = true;
    }
  });

  // Line 0 is blank; line 1 is quoted text the wrap must not clobber.
  add("\nQUOTED TEXT");
  ed.cursor_up();
  EXPECT_EQ(0, ed.curli);

  add("12345 12345 12345 XXXYY");

  // The quoted line must still be present and unchanged, after the paragraph.
  bool found = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    if (line_text(ed.line(i)) == "QUOTED TEXT") {
      found = true;
      EXPECT_GT(i, 0);
    }
  }
  EXPECT_TRUE(found);
  EXPECT_GE(wwiv::stl::size_int(ed), 3);

  // #1343 display: the wrap must invalidate through EOF so the view
  // redraws the lines that were shifted down, not just the new wrap line.
  EXPECT_TRUE(saw_invalidate_to_eof);
}

// #1343: a long word with no spaces takes the character-wrap path, which
// used to do "++curli" without insert_line() and overwrote the next line.
TEST_F(FsedModelWithViewTest, CharacterWrap_DoesNotOverwriteLinesBelow) {
  ed.set_max_line_len(20);
  add("\nQUOTED TEXT");
  ed.cursor_up();
  add("abcdefghijklmnopqrstuvwxyz");

  bool found = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    if (line_text(ed.line(i)) == "QUOTED TEXT") {
      found = true;
      EXPECT_GT(i, 0);
    }
  }
  EXPECT_TRUE(found);
  // 26 letters at width 20 should be two lines plus the quoted line.
  EXPECT_GE(wwiv::stl::size_int(ed), 3);
  EXPECT_EQ("abcdefghijklmnopqrst", line_text(ed.line(0)));
  EXPECT_EQ("uvwxyz", line_text(ed.line(1)));
  EXPECT_TRUE(ed.line(0).wrapped());
}

// #1344: inserting in the middle of a full, hard-broken line must wrap
// onto a new line instead of growing past the screen width (and must
// not overwrite the next unwrapped paragraph).
TEST_F(FsedModelWithViewTest, MidLineInsert_WrapsWithoutClobberingNextParagraph) {
  ed.set_max_line_len(20);
  // 19 characters so typing them does not itself trigger a wrap.
  add("12345 12345 12345 1");
  EXPECT_EQ(19, wwiv::stl::size_int(ed.curline()));
  ed.enter();
  add("NEXT PARAGRAPH");
  ed.cursor_up();
  ed.cursor_home();
  // Insert at the start of the full line.
  add("ZZ ");

  bool found = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    if (line_text(ed.line(i)) == "NEXT PARAGRAPH") {
      found = true;
    }
  }
  EXPECT_TRUE(found);
  EXPECT_LE(wwiv::stl::size_int(ed.line(0)), 20);
  EXPECT_TRUE(ed.line(0).wrapped());
  // The characters we shifted off the first line must still exist.
  const auto all = joined_text(ed);
  EXPECT_NE(std::string::npos, all.find("ZZ 12345 12345 12345 1"));
  EXPECT_NE(std::string::npos, all.find("NEXT PARAGRAPH"));
}

// #1344: inserting into an already soft-wrapped paragraph must keep every
// character (with spaces intact) and must not exceed the max width.  Overflow
// reflows into the continuation lines of the same paragraph.
TEST_F(FsedModelWithViewTest, MidLineInsert_ReflowsSoftWrappedParagraph) {
  ed.set_max_line_len(20);
  add("12345 12345 12345 XXXYY");
  ASSERT_GE(wwiv::stl::size_int(ed), 2);
  ASSERT_TRUE(ed.line(0).wrapped());
  const auto before = joined_text(ed);

  // Go back to the start of the paragraph and insert a short prefix.
  while (ed.curli > 0) {
    ed.cursor_up();
  }
  ed.cursor_home();
  add("ZZ ");

  const auto after = joined_text(ed);
  EXPECT_NE(std::string::npos, after.find("ZZ "));
  // Every original character should still be present, in order, after the prefix.
  EXPECT_EQ(std::string("ZZ ") + before, after);
  // No line in the paragraph should exceed the max width.
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), 20) << "line " << i;
  }
}


// Backspace at column 0 of a line that does not fit entirely on the line
// above must pull back through the last space in the remaining width, not
// a single character (the old "space = expr > 0" precedence bug).
TEST_F(FsedModelWithViewTest, BackspaceJoin_PullsWholeWord) {
  ed.set_max_line_len(20);
  add("AAAA \nBBB CCC DDD EEE");
  ed.cursor_home();
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(0, ed.cx);

  ed.bs();

  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(5, ed.cx);
  EXPECT_EQ("AAAA BBB CCC DDD", line_text(ed.line(0)));
  EXPECT_EQ(" EEE", line_text(ed.line(1)));
}

// When the next line fits on the previous one, backspace at column 0
// joins them into a single line.
TEST_F(FsedModelWithViewTest, BackspaceJoin_FitsEntirely) {
  ed.set_max_line_len(20);
  add("AAA\nBBB");
  ed.cursor_home();
  ed.bs();

  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(4, ed.cx);
  EXPECT_EQ(1, wwiv::stl::size_int(ed));
  EXPECT_EQ("AAA BBB", line_text(ed.line(0)));
}

// Backspace on the top visible row must scroll the viewport instead of
// driving cy negative.
TEST_F(FsedModelWithViewTest, Backspace_AtTopOfViewport_DoesNotGoNegative) {
  add_test_lines(100);
  ed.cursor_pgup();
  EXPECT_EQ(0, ed.cy);
  EXPECT_EQ(90, ed.curli);
  ed.cursor_home();

  ed.bs();

  EXPECT_GE(ed.cy, 0);
  EXPECT_EQ(0, ed.cy);
  EXPECT_EQ(89, ed.curli);
  EXPECT_EQ(89, view->top_line());
}

TEST_F(FsedModelWithViewTest, CursorLeftRight_WrapAcrossLines) {
  add("Hello\nWorld");
  EXPECT_EQ(1, ed.curli);
  ed.cursor_home();
  EXPECT_EQ(0, ed.cx);

  ed.cursor_left();
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(5, ed.cx);
  EXPECT_EQ(0, ed.cy);

  ed.cursor_right();
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(0, ed.cx);
  EXPECT_EQ(1, ed.cy);

  // Left at the start of the document is a no-op.
  ed.cursor_up();
  ed.cursor_home();
  ed.cursor_left();
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(0, ed.cx);

  // Right at the end of the last line is a no-op.
  ed.cursor_down();
  ed.cursor_end();
  const auto end_cx = ed.cx;
  ed.cursor_right();
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(end_cx, ed.cx);
}

TEST_F(FsedModelWithViewTest, CursorLeft_AtTopOfViewport_Scrolls) {
  add_test_lines(100);
  ed.cursor_pgup();
  EXPECT_EQ(0, ed.cy);
  EXPECT_EQ(90, ed.curli);
  ed.cursor_home();

  ed.cursor_left();

  EXPECT_GE(ed.cy, 0);
  EXPECT_EQ(0, ed.cy);
  EXPECT_EQ(89, ed.curli);
  EXPECT_EQ(89, view->top_line());
  EXPECT_EQ(wwiv::stl::size_int(ed.line(89)), ed.cx);
}


// Reproduce the test-video case: a full-width quote line, a hard break, then
// a soft-wrapped paragraph.  Inserting at column 0 of the quote must wrap at
// a word boundary (not "Maryla"/"nd.") and must not glue overflow onto the
// next paragraph ("nd.Trying", "hisextend", "umpsover").
TEST_F(FsedModelWithViewTest, InsertAtStartOfFullQuote_WrapsAtWordBoundary) {
  const std::string quote =
      "U> I find it funny how many people on here are in or are from Maryland.";
  const std::string para =
      "Trying this again with some FSED changes I'm working on. I need to make this "
      "extend past a couple lines, so sorry about the noise. The quick brown fox jumps "
      "over the lazy dog.";
  ed.set_max_line_len(static_cast<int>(quote.size()));
  add(quote);
  ed.enter();
  add(para);

  while (ed.curli > 0) {
    ed.cursor_up();
  }
  ed.cursor_home();
  add("line 3");

  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    const auto t = line_text(ed.line(i));
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), static_cast<int>(quote.size())) << t;
    if (t.size() >= 6) {
      EXPECT_NE("Maryla", t.substr(t.size() - 6)) << t;
    }
    EXPECT_NE("nd.", t);
  }
  const auto all = joined_text(ed);
  EXPECT_NE(std::string::npos, all.find("Maryland."));
  EXPECT_NE(std::string::npos, all.find("line 3"));
  EXPECT_NE(std::string::npos, all.find("Trying this again"));
  EXPECT_EQ(std::string::npos, all.find("hisextend"));
  EXPECT_EQ(std::string::npos, all.find("umpsover"));
  // joined_text concatenates hard-broken lines with no separator, so
  // "Maryland." + "Trying" looks mashed in 'all'.  Check the actual lines.
  bool found_trying = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    const auto t = line_text(ed.line(i));
    EXPECT_EQ(std::string::npos, t.find("nd.Trying")) << t;
    EXPECT_EQ(std::string::npos, t.find("Maryland.Trying")) << t;
    if (t.find("Trying this again") != std::string::npos) {
      found_trying = true;
      EXPECT_EQ(std::string::npos, t.find("Maryland.")) << t;
    }
  }
  EXPECT_TRUE(found_trying);
}

TEST_F(FsedModelWithViewTest, EnterMidLine_DoesNotConcatenateOntoNextParagraph) {
  const std::string quote =
      "U> I find it funny how many people on here are in or are from Maryland.";
  ed.set_max_line_len(static_cast<int>(quote.size()));
  add(quote);
  ed.enter();
  add("Trying this again");
  while (ed.curli > 0) {
    ed.cursor_up();
  }
  ed.cursor_end();
  for (int i = 0; i < 9; i++) {
    ed.cursor_left(); // just before "Maryland."
  }
  ed.enter();

  const auto all = joined_text(ed);
  EXPECT_NE(std::string::npos, all.find("Trying this again"));
  bool found_trying = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    const auto t = line_text(ed.line(i));
    EXPECT_EQ(std::string::npos, t.find("nd.Trying")) << t;
    EXPECT_EQ(std::string::npos, t.find("Maryland.Trying")) << t;
    if (t.find("Trying this again") != std::string::npos) {
      found_trying = true;
      EXPECT_EQ(std::string::npos, t.find("Maryland.")) << t;
    }
  }
  EXPECT_TRUE(found_trying);
  bool found_para = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), static_cast<int>(quote.size()));
    if (line_text(ed.line(i)).find("Trying this again") == 0) {
      found_para = true;
    }
  }
  EXPECT_TRUE(found_para);
}

TEST_F(FsedModelWithViewTest, BackspaceJoin_PreservesSpaceAfterMaryland) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  add("are from Maryland.\nTrying this");
  ed.cursor_home();
  ed.bs();

  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ("are from Maryland. Trying this", line_text(ed.line(0)));
  EXPECT_EQ(std::string::npos, joined_text(ed).find("Maryland.Trying"));
}

// After a wrap, deleting one character must not swallow a neighbor
// (the test video lost the "g" from "Trying" / "gthis").
TEST_F(FsedModelWithViewTest, DeleteAfterWrap_DoesNotLoseCharacters) {
  ed.set_max_line_len(20);
  add("12345 12345 12345 XXXYY");
  ASSERT_GE(wwiv::stl::size_int(ed), 2);
  ASSERT_TRUE(ed.line(0).wrapped());
  const auto before = joined_text(ed);

  while (ed.curli > 1) {
    ed.cursor_up();
  }
  if (ed.curli == 0) {
    ed.cursor_down();
  }
  ed.cursor_home();
  ASSERT_GT(wwiv::stl::size_int(ed.curline()), 0);
  const auto continuation = line_text(ed.curline());
  const char removed = continuation.front();
  const auto rest = continuation.substr(1);
  ed.del();

  const auto after = joined_text(ed);
  EXPECT_EQ(before.size() - 1, after.size());
  const auto at = before.rfind(std::string(1, removed) + rest);
  ASSERT_NE(std::string::npos, at);
  EXPECT_EQ(before.substr(0, at) + before.substr(at + 1), after);
}


// The old wrap heuristic required the last space to be in the second half
// of the line, otherwise it character-wrapped.  A space in the first half
// plus a long last word must still wrap at that space, not mid-word.
TEST_F(FsedModelWithViewTest, WrapsAtLastSpaceEvenIfInFirstHalf) {
  ed.set_max_line_len(20);
  add("1234567 123456789012345");
  EXPECT_EQ("1234567 ", line_text(ed.line(0)));
  EXPECT_TRUE(ed.line(0).wrapped());
  EXPECT_EQ("1234567 123456789012345", joined_text(ed));
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), 20) << line_text(ed.line(i));
  }
}


// Frank's video A: typing at the end of a soft-wrapped paragraph must flow
// into the next continuation, not leave a dangling overflow line.  The BBS
// default max_line_len_ is 79; runtime wraps at screen width minus 1
// (79 on an 80-column terminal) so a full-width write cannot autowrap
// onto the status bar.
// "Alaska... I" is 74 characters, so " am g" reaches 79 and must wrap.
TEST_F(FsedModelWithViewTest, ParagraphReflow_OverflowJoinsContinuation) {
  const std::string line0 =
      "Alaska and Spain were my last two commands while I was still in uniform. I";
  const std::string line1 =
      "retired from the Navy in Laurel, but I continued doing the same job for the";
  const std::string line2 = "next thirty years.";
  ASSERT_EQ(74, static_cast<int>(line0.size()));
  ASSERT_EQ(75, static_cast<int>(line1.size()));

  ed.set_max_line_len(79);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, line0);
  lines.emplace_back(true, line1);
  lines.emplace_back(false, line2);
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cy = 0;
  ed.cx = wwiv::stl::size_int(ed.line(0));
  add(" am g");

  const auto all = joined_text(ed);
  EXPECT_EQ(
      "Alaska and Spain were my last two commands while I was still in uniform. I am g retired from the Navy in Laurel, but I continued doing the same job for the next thirty years.",
      all);
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), 79) << line_text(ed.line(i));
  }
  // Overflow must sit on the continuation, not a stranded line above "retired".
  bool retired_with_overflow = false;
  int retired_line = -1;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    const auto t = line_text(ed.line(i));
    if (t.find("retired") != std::string::npos) {
      retired_line = i;
      if (t.find("g retired") != std::string::npos || t.find("am g") != std::string::npos) {
        retired_with_overflow = true;
      }
    }
  }
  EXPECT_TRUE(retired_with_overflow) << all;
  EXPECT_GT(retired_line, 0);
  EXPECT_TRUE(ed.line(0).wrapped());
  EXPECT_GE(wwiv::stl::size_int(ed.line(0)), 70);
  // A new hard-broken overflow line would bump this to 4.
  EXPECT_LE(wwiv::stl::size_int(ed), 3);
}

// Deleting in a soft-wrapped paragraph must pull words back up.
TEST_F(FsedModelWithViewTest, ParagraphReflow_DeletePullsWordsUp) {
  ed.set_max_line_len(20);
  add("12345 12345 12345 12345 12345");
  ASSERT_GE(wwiv::stl::size_int(ed), 2);
  ASSERT_TRUE(ed.line(0).wrapped());
  const int lines_before = wwiv::stl::size_int(ed);

  while (ed.curli > 0) {
    ed.cursor_up();
  }
  ed.cursor_home();
  // Remove the first word and its trailing space so the next word can move up.
  for (int i = 0; i < 6; i++) {
    ed.del();
  }

  const auto all = joined_text(ed);
  EXPECT_EQ("12345 12345 12345 12345", all);
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), 20) << line_text(ed.line(i));
  }
  EXPECT_LE(wwiv::stl::size_int(ed), lines_before);
  EXPECT_EQ("12345 12345 12345 ", line_text(ed.line(0)));
}

// Video B: inserting at column 0 of a full-width line must wrap rather than
// leave text past max_line_len.  Runtime wrap is screen width minus 1 (79).
TEST_F(FsedModelWithViewTest, MidLineInsert_OnFullWidthLine_WrapsAtWidthMinusOne) {
  const std::string retired =
      "retired from the Navy in Laurel, but I continued doing the same job for the";
  const std::string full = retired + " 123"; // 79 characters
  ASSERT_EQ(79, static_cast<int>(full.size()));

  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, full);
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cy = 0;
  ed.cx = 0;
  add("I ");

  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), 79) << line_text(ed.line(i));
  }
  EXPECT_TRUE(ed.line(0).wrapped());
  EXPECT_GE(wwiv::stl::size_int(ed), 2);
  const auto all = joined_text(ed);
  EXPECT_NE(std::string::npos, all.find("I "));
  EXPECT_NE(std::string::npos, all.find(retired));
  EXPECT_NE(std::string::npos, all.find(" 123"));
  EXPECT_EQ("I " + full, all);
}

// Video C: jumping to the end of a long message must keep cy inside the
// viewport (not on the status-bar row).
TEST_F(FsedModelWithViewTest, CursorEof_StaysInsideViewport) {
  add_test_lines(100);
  // Each line is added with a trailing enter(), so the last line is empty
  // and curli is size-1 (100), not 99.
  ed.cursor_eof();

  EXPECT_EQ(wwiv::stl::size_int(ed) - 1, ed.curli);
  EXPECT_GE(ed.cy, 0);
  EXPECT_LE(ed.cy, view->max_view_lines());
  EXPECT_EQ(ed.curli, view->top_line() + ed.cy);
  EXPECT_EQ(wwiv::stl::size_int(ed.curline()), ed.cx);
}

TEST_F(FsedModelWithViewTest, EnterAtBottom_StaysInsideViewport) {
  add_test_lines(15);
  ed.cursor_eof();
  EXPECT_LE(ed.cy, view->max_view_lines());
  ed.enter();
  EXPECT_GE(ed.cy, 0);
  EXPECT_LE(ed.cy, view->max_view_lines());
  EXPECT_EQ(ed.curli, view->top_line() + ed.cy);
}

// Soft-wrap marker must stay a flag, not a visible cell, when saving/loading.
TEST_F(FsedModelWithViewTest, ToLines_SoftWrapMarkerIsNotText) {
  ed.set_max_line_len(20);
  add("12345 12345 12345 XXXYY");
  ASSERT_TRUE(ed.line(0).wrapped());
  const auto saved = ed.to_lines(true);
  ASSERT_GE(saved.size(), 2u);
  EXPECT_EQ('\x1', saved[0].back());
  EXPECT_EQ(std::string::npos, saved[0].substr(0, saved[0].size() - 1).find('\x1'));

  wwiv::fsed::line_t reloaded(true, saved[0]);
  EXPECT_TRUE(reloaded.wrapped());
  const auto t = line_text(reloaded);
  EXPECT_EQ(std::string::npos, t.find('\x1'));
  EXPECT_EQ(saved[0].substr(0, saved[0].size() - 1), t);
}


static void expect_viewport_consistent(const wwiv::fsed::FsedModel& ed, const FakeView& view,
                                       const char* where) {
  EXPECT_GE(ed.cy, 0) << where;
  EXPECT_LE(ed.cy, view.max_view_lines()) << where;
  EXPECT_GE(view.top_line(), 0) << where;
  EXPECT_EQ(ed.curli, view.top_line() + ed.cy) << where;
}

// Enter on the last visible row must scroll top_line, not grow cy past the
// viewport (the paste path: each CR is enter()).
TEST_F(FsedModelWithViewTest, EnterAtBottom_ScrollsTopLine) {
  const int vis = view->max_view_lines(); // max cy; visible rows = vis+1
  for (int i = 0; i < vis; i++) {
    ed.enter();
    expect_viewport_consistent(ed, *view, "filling");
  }
  EXPECT_EQ(0, view->top_line());
  EXPECT_EQ(vis, ed.cy);
  EXPECT_EQ(vis, ed.curli);

  ed.enter();
  expect_viewport_consistent(ed, *view, "first scroll");
  EXPECT_EQ(1, view->top_line());
  EXPECT_EQ(vis, ed.cy);
  EXPECT_EQ(vis + 1, ed.curli);

  for (int i = 0; i < 5; i++) {
    ed.enter();
    expect_viewport_consistent(ed, *view, "more enters");
  }
  EXPECT_EQ(6, view->top_line());
}

// Simulate a web-terminal paste: a long burst of characters and CRs, including
// blank lines and lines longer than the viewport width.
TEST_F(FsedModelWithViewTest, PasteBurst_LongDocument_ViewportConsistent) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(view->max_view_columns()));
  std::string burst;
  burst += "# Title\n\n";
  for (int i = 0; i < 120; i++) {
    if (i % 7 == 0) {
      burst += "\n";
      continue;
    }
    if (i % 5 == 0) {
      burst += "This is a long pasted line that will wrap past the viewport width for sure!\n";
      continue;
    }
    burst += fmt::format("Line number {} of the pasted document.\n", i);
  }
  add(burst);
  expect_viewport_consistent(ed, *view, "after paste");
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), ed.max_line_len()) << line_text(ed.line(i));
  }
  EXPECT_GT(view->top_line(), 0);
  EXPECT_GT(ed.curli, view->max_view_lines());

  // Scroll to the top, then back to the bottom.
  while (ed.curli > 0) {
    ed.cursor_up();
    expect_viewport_consistent(ed, *view, "scrolling up");
  }
  EXPECT_EQ(0, view->top_line());
  EXPECT_EQ(0, ed.cy);

  while (ed.curli < wwiv::stl::size_int(ed) - 1) {
    ed.cursor_down();
    expect_viewport_consistent(ed, *view, "scrolling down");
  }
  EXPECT_EQ(ed.curli, view->top_line() + ed.cy);
  EXPECT_LE(ed.cy, view->max_view_lines());
}

TEST_F(FsedModelWithViewTest, ScrollUpDown_ShortThenLong) {
  add_test_lines(40);
  ed.cursor_eof();
  expect_viewport_consistent(ed, *view, "eof");
  const int bottom_top = view->top_line();
  EXPECT_GT(bottom_top, 0);

  for (int i = 0; i < 15; i++) {
    ed.cursor_up();
    expect_viewport_consistent(ed, *view, "up");
  }
  for (int i = 0; i < 30; i++) {
    ed.cursor_down();
    expect_viewport_consistent(ed, *view, "down");
  }
  expect_viewport_consistent(ed, *view, "done");
}


// Apply a paste the same way the FSED key loop does: CR and a lone LF
// start a new line; LF after CR is ignored (Windows CRLF).
static void paste_keys(wwiv::fsed::FsedModel& ed, const std::string& s) {
  bool last_was_cr = false;
  for (const unsigned char ch : s) {
    if (wwiv::fsed::consume_line_break(static_cast<int>(ch), last_was_cr)) {
      ed.enter();
      continue;
    }
    if (ch >= 32) {
      ed.add(static_cast<char>(ch));
    }
  }
}

static int max_line_cells(const wwiv::fsed::FsedModel& ed) {
  int m = 0;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    m = std::max(m, wwiv::stl::size_int(ed.line(i)));
  }
  return m;
}

TEST_F(FsedModelWithViewTest, Paste_CrLf_LongListItemsWrapAndDoNotDuplicate) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  const std::string burst =
      "Ordinary paragraph that has plenty of spaces and wraps cleanly onto the next editor row.\r\n"
      "\r\n"
      "1. **Build + tokenizer**  CMake/FindHunspell, `SpellDictionary` + stub, `spell_text` and tests. No UI, no config schema.\r\n"
      "2. **Config + FSED UI** \xE2\x80\x94 `spell_config_t`, menuset field, sidecar + word lists, defaults **P**.\r\n"
      "A digit applies that suggestion; then reflow. Ignore (I) skips this occurrence; 'G' ignores that word for the rest of the pass. 'A' adds the word to the user's personal dictionary.\r\n"
      "5. **Scope:** FSED only for v1, or should the line editor get a later hook?\r\n";
  paste_keys(ed, burst);

  EXPECT_LE(max_line_cells(ed), ed.max_line_len());
  bool found_item1 = false;
  bool found_scope = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    const auto t = line_text(ed.line(i));
    if (t.find("1. **Build + tokenizer**") == 0) {
      found_item1 = true;
      EXPECT_LE(wwiv::stl::size_int(ed.line(i)), ed.max_line_len()) << t;
      // The rest of the list item must continue on the next soft-wrapped line,
      // not be cut off in the model.
      EXPECT_TRUE(ed.line(i).wrapped());
      ASSERT_LT(i + 1, wwiv::stl::size_int(ed));
      EXPECT_NE(std::string::npos, line_text(ed.line(i + 1)).find("No UI, no config schema."));
    }
    if (t.find("5. **Scope:**") == 0) {
      found_scope = true;
    }
    if (i > 0 && !t.empty()) {
      EXPECT_NE(t, line_text(ed.line(i - 1))) << "consecutive duplicate line at " << i;
    }
  }
  EXPECT_TRUE(found_item1);
  EXPECT_TRUE(found_scope);
  expect_viewport_consistent(ed, *view, "after crlf paste");
}

TEST_F(FsedModelWithViewTest, Paste_UnixLf_KeepsHardBreaksAndWraps) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  const std::string burst =
      "1. **Build + tokenizer**  CMake/FindHunspell, `SpellDictionary` + stub, `spell_text` and tests.\n"
      "5. **Scope:** FSED only for v1, or should the line editor get a later hook?\n";
  paste_keys(ed, burst);

  EXPECT_LE(max_line_cells(ed), ed.max_line_len());
  bool found_item1 = false;
  bool found_scope = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    const auto t = line_text(ed.line(i));
    if (t.find("1. **Build + tokenizer**") == 0) {
      found_item1 = true;
    }
    if (t.find("5. **Scope:**") == 0) {
      found_scope = true;
      // A lone LF must start a new paragraph, not join this onto item 1.
      EXPECT_EQ(std::string::npos, t.find("spell_text"));
    }
  }
  EXPECT_TRUE(found_item1);
  EXPECT_TRUE(found_scope);
}

TEST_F(FsedModelWithViewTest, WrapOntoNextRow_NewLineHasOnlyOverflow) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  const std::string line = "5. **Scope:** FSED only for v1, or should the line editor get a later hook?";
  ASSERT_LT(static_cast<int>(line.size()), ed.max_line_len());
  paste_keys(ed, line);
  ASSERT_EQ(1, wwiv::stl::size_int(ed)); // may be 2 if trailing empty? no newline
  // Type enough to wrap the last word onto a new row.
  paste_keys(ed, " extra words that force a wrap onto the next editor row now");
  EXPECT_LE(max_line_cells(ed), ed.max_line_len());
  EXPECT_GE(wwiv::stl::size_int(ed), 2);
  EXPECT_TRUE(ed.line(0).wrapped());
  const auto last = line_text(ed.line(wwiv::stl::size_int(ed) - 1));
  // The new row is only the overflow; it must not still contain the whole
  // original line (the stale-tail bug).
  EXPECT_EQ(std::string::npos, last.find("5. **Scope:**"));
  EXPECT_NE(std::string::npos, joined_text(ed).find("later hook?"));
  EXPECT_NE(std::string::npos, joined_text(ed).find("extra words that force a wrap"));
}

TEST_F(FsedModelWithViewTest, Paste_PipeCodesStayInTheLine) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  paste_keys(ed, "strip heart and pipe (`|#n`, `|nn`) codes; skip quoted lines.\r\n");
  bool found = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    const auto t = line_text(ed.line(i));
    if (t.find("|#n") != std::string::npos || t.find("|nn") != std::string::npos) {
      found = true;
    }
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), ed.max_line_len()) << t;
  }
  EXPECT_TRUE(found);
}


// Exact last block of the spellcheck plan (Unix newlines;
// item 4 uses typographic quotes).  Wrapped at 79 this is about 12 lines,
// but a sysop paste of the whole plan is 173 lines and hits
// GetMaxMessageLinesAllowed() (120).  Refusing to reflow at that cap
// left these items wider than the screen.
static const char kOpenQuestionsBlock[] =
    "## Open questions for Rushfan\n"
    "\n"
    "1. **License:** is optional, dynamically linked Hunspell acceptable for an Apache-2.0 tree? Static vcpkg linking on Windows may be harder. Alternative engines?\n"
    "2. **User storage:** agree on the `data/spell/users/{usernum}.json` sidecar, or prefer burning `res_byte`/`res_char` in `userrec` (without changing the 1024-byte layout)?\n"
    "3. **Dictionaries:** require the sysop to install them, or ship `en_US` under `install/dict`?\n"
    "4. **Save behavior:** auto-run the walk on Save when enabled (as above), or prompt \xE2\x80\x9CSpell check before saving?\xE2\x80\x9D first?\n"
    "5. **Scope:** FSED only for v1, or should the line editor get a later hook?\n";

static void expect_open_questions_wrapped(const wwiv::fsed::FsedModel& ed,
                                          const char* where) {
  EXPECT_LE(max_line_cells(ed), ed.max_line_len()) << where;
  const auto all = joined_text(ed);
  EXPECT_NE(std::string::npos, all.find("Apache-2.0 tree?")) << where;
  EXPECT_NE(std::string::npos, all.find("or prefer burning `res_byte`")) << where;
  EXPECT_NE(std::string::npos, all.find("`install/dict`?")) << where;
  EXPECT_NE(std::string::npos, all.find("4. **Save behavior:**")) << where;
  EXPECT_NE(std::string::npos, all.find("5. **Scope:** FSED only for v1")) << where;

  bool saw_apache = false;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    const auto t = line_text(ed.line(i));
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), ed.max_line_len()) << where << " :" << t;
    // Mid-word terminal autowrap of unwrapped item 1 split at column 80:
    // "... an Apach" / "e-2.0 tree?...".  Word wrap keeps Apache-2.0 intact.
    EXPECT_NE(0u, t.find("e-2.0 tree?")) << where << " :" << t;
    EXPECT_FALSE(t.size() >= 5 && t.compare(t.size() - 5, 5, "Apach") == 0) << where << " :" << t;
    if (t.find("Apache-2.0") != std::string::npos) {
      saw_apache = true;
    }
    if (t.find("2. **User storage:**") == 0) {
      EXPECT_TRUE(ed.line(i).wrapped()) << where;
      ASSERT_LT(i + 1, wwiv::stl::size_int(ed)) << where;
      EXPECT_NE(std::string::npos, line_text(ed.line(i + 1)).find("or prefer burning"))
          << where;
    }
  }
  EXPECT_TRUE(saw_apache) << where;
}

static std::string crlf_copy(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (char c : s) {
    if (c == '\n') {
      out += "\r\n";
    } else {
      out += c;
    }
  }
  return out;
}

TEST_F(FsedModelWithViewTest, Paste_OpenQuestionsBlock_WrapsAtWordBoundaries) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  paste_keys(ed, kOpenQuestionsBlock);
  expect_open_questions_wrapped(ed, "unix lf, under maxli");
  expect_viewport_consistent(ed, *view, "unix lf, under maxli");
}

TEST_F(FsedModelWithViewTest, Paste_OpenQuestionsBlock_CrLf_WrapsAtWordBoundaries) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  paste_keys(ed, crlf_copy(kOpenQuestionsBlock));
  expect_open_questions_wrapped(ed, "crlf, under maxli");
}

// Sysop cap is 120 lines.  Fill almost to that cap, then paste the exact
// final block.  The message must never grow past maxli, and no line may be
// left wider than the screen (refusing to reflow used to leave 159/170-
// character lines that the terminal autowrapped mid-word at column 80).
// Text that does not fit is dropped, as with any other key at the limit.
static void expect_capped_at_maxli(wwiv::fsed::FsedModel& ed, const char* where) {
  EXPECT_LE(wwiv::stl::size_int(ed), ed.maxli()) << where;
  EXPECT_LE(max_line_cells(ed), ed.max_line_len()) << where;
  const auto lines = ed.to_lines(true);
  EXPECT_LE(wwiv::stl::size_int(lines), ed.maxli()) << where;
  const auto all = joined_text(ed);
  EXPECT_NE(std::string::npos, all.find("## Open questions for Rushfan")) << where;
  // The start of item 1 fits; the rest of the block is past the limit.
  EXPECT_NE(std::string::npos, all.find("1. **License:**")) << where;
  EXPECT_EQ(std::string::npos, all.find("5. **Scope:**")) << where;
}

static std::string filler_then(const std::string& tail, int n) {
  std::string burst;
  for (int i = 0; i < n; i++) {
    burst += "Filler line.\n";
  }
  return burst + tail;
}

TEST_F(FsedModelWithViewTest, Paste_OpenQuestionsBlock_AtSysopMaxli_StopsAtLimit) {
  wwiv::fsed::FsedModel ed120{120};
  auto v = std::make_shared<FakeView>();
  ed120.set_view(v);
  ed120.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  // 117 short lines plus the heading/blank of the block leaves one line
  // for item 1, which needs two once wrapped.
  paste_keys(ed120, filler_then(kOpenQuestionsBlock, 117));
  expect_capped_at_maxli(ed120, "unix lf, at sysop maxli");
  expect_viewport_consistent(ed120, *v, "unix lf, at sysop maxli");
}

TEST_F(FsedModelWithViewTest, Paste_OpenQuestionsBlock_AtSysopMaxli_CrLf_StopsAtLimit) {
  wwiv::fsed::FsedModel ed120{120};
  auto v = std::make_shared<FakeView>();
  ed120.set_view(v);
  ed120.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  paste_keys(ed120, filler_then(crlf_copy(kOpenQuestionsBlock), 117));
  expect_capped_at_maxli(ed120, "crlf, at sysop maxli");
}

// A single wrapped paragraph must not grow past maxli either, and the
// character that would need the extra line is rejected, not kept.
TEST_F(FsedModelWithViewTest, Wrap_AtMaxli_RejectsCharacterInsteadOfGrowing) {
  wwiv::fsed::FsedModel small{2};
  auto v = std::make_shared<FakeView>();
  small.set_view(v);
  small.set_max_line_len(10);
  for (const char c : std::string("aaaa bbbb cccc dddd")) {
    small.add(c);
  }
  ASSERT_EQ(2, wwiv::stl::size_int(small));
  // Filling the second line is fine; one more character needs a third line.
  EXPECT_NE(wwiv::fsed::editor_add_result_t::error, small.add('x'));
  ASSERT_EQ(2, wwiv::stl::size_int(small));
  const auto before = joined_text(small);
  const auto cx = small.cx;
  const auto curli = small.curli;
  EXPECT_EQ(wwiv::fsed::editor_add_result_t::error, small.add('y'));
  EXPECT_EQ(2, wwiv::stl::size_int(small));
  EXPECT_LE(max_line_cells(small), small.max_line_len());
  EXPECT_EQ(before, joined_text(small));
  EXPECT_EQ(curli, small.curli);
  EXPECT_EQ(cx, small.cx);
}

TEST_F(FsedModelWithViewTest, Enter_AtMaxli_DoesNotAddALine) {
  wwiv::fsed::FsedModel small{2};
  auto v = std::make_shared<FakeView>();
  small.set_view(v);
  small.add('a');
  EXPECT_TRUE(small.enter());
  small.add('b');
  EXPECT_FALSE(small.enter());
  EXPECT_EQ(2, wwiv::stl::size_int(small));
  EXPECT_EQ(1, small.curli);
  EXPECT_EQ(1, small.cx);
}

// ---------------------------------------------------------------------------
// Delete at the end of a line pulls the next line up.
// ---------------------------------------------------------------------------

static std::vector<std::string> all_line_texts(const wwiv::fsed::FsedModel& ed) {
  std::vector<std::string> out;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    out.push_back(line_text(ed.line(i)));
  }
  return out;
}

static std::string dump_lines(const wwiv::fsed::FsedModel& ed) {
  std::string out;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    out += fmt::format("[{}]{}\"{}\" ", i, ed.line(i).wrapped() ? "w" : " ", line_text(ed.line(i)));
  }
  return out;
}

// Records every redraw range the model reports.
struct RangeLog {
  std::vector<wwiv::fsed::editor_range_t> ranges;
  void attach(wwiv::fsed::FsedModel& ed) {
    ed.add_callback(
        [this](wwiv::fsed::FsedModel&, wwiv::fsed::editor_range_t r) { ranges.push_back(r); });
  }
  bool any_to_eof(const wwiv::fsed::FsedModel& ed) const {
    for (const auto& r : ranges) {
      if (r.end.line >= wwiv::stl::size_int(ed) - 1 && r.start.line <= ed.curli) {
        return true;
      }
    }
    return false;
  }
};

TEST_F(FsedModelWithViewTest, DeleteEol_LastLine_NoOp) {
  add("Hello\nWorld");
  ed.cursor_end();
  EXPECT_EQ(1, ed.curli);
  EXPECT_FALSE(ed.del());
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(5, ed.cx);
  EXPECT_EQ(2, wwiv::stl::size_int(ed));
  EXPECT_EQ("World", line_text(ed.line(1)));
}

TEST_F(FsedModelWithViewTest, DeleteEol_MidLine_Unchanged) {
  add("Hello\nWorld");
  ed.cursor_up();
  ed.cursor_home();
  ed.cursor_right();
  EXPECT_TRUE(ed.del());
  EXPECT_EQ("Hllo", line_text(ed.line(0)));
  EXPECT_EQ("World", line_text(ed.line(1)));
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(1, ed.cx);
}

TEST_F(FsedModelWithViewTest, DeleteEol_EmptyCurrentLine_NextLineMovesUp) {
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "");
  lines.emplace_back(false, "Next line");
  lines.emplace_back(false, "After");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 0;
  RangeLog log;
  log.attach(ed);

  EXPECT_TRUE(ed.del());

  EXPECT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("Next line", line_text(ed.line(0)));
  EXPECT_EQ("After", line_text(ed.line(1)));
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(0, ed.cx);
  EXPECT_TRUE(log.any_to_eof(ed));
}

TEST_F(FsedModelWithViewTest, DeleteEol_BlankNextLine_RemovesBlank) {
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "First");
  lines.emplace_back(false, "");
  lines.emplace_back(false, "Second");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 5;
  RangeLog log;
  log.attach(ed);

  EXPECT_TRUE(ed.del());

  EXPECT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("First", line_text(ed.line(0)));
  EXPECT_EQ("Second", line_text(ed.line(1)));
  EXPECT_FALSE(ed.line(0).wrapped());
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(5, ed.cx);
  EXPECT_TRUE(log.any_to_eof(ed));

  // A second Delete joins "Second" onto "First".
  EXPECT_TRUE(ed.del());
  EXPECT_EQ(1, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("First Second", line_text(ed.line(0)));
  EXPECT_EQ(5, ed.cx);
}

TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_JoinsShortLines) {
  ed.set_max_line_len(40);
  add("Hello\nWorld");
  ed.cursor_up();
  ed.cursor_end();
  EXPECT_EQ(5, ed.cx);

  EXPECT_TRUE(ed.del());

  EXPECT_EQ(1, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("Hello World", line_text(ed.line(0)));
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(5, ed.cx);
}

TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_KeepsExistingSpace) {
  ed.set_max_line_len(40);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "Hello ");
  lines.emplace_back(false, "World");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 6;

  EXPECT_TRUE(ed.del());

  EXPECT_EQ(1, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("Hello World", line_text(ed.line(0)));
  EXPECT_EQ(6, ed.cx);
}

TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_DoesNotGlueWords) {
  ed.set_max_line_len(wwiv::fsed::editor_wrap_columns(80));
  add("are from Maryland.\nTrying this");
  ed.cursor_up();
  ed.cursor_end();

  EXPECT_TRUE(ed.del());

  EXPECT_EQ("are from Maryland. Trying this", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ(std::string::npos, joined_text(ed).find("Maryland.Trying"));
  EXPECT_EQ(static_cast<int>(std::string("are from Maryland.").size()), ed.cx);
}

TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_ReflowsMultiLineParagraph) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "Short one");
  lines.emplace_back(true, "aaaa bbbb cccc dddd ");
  lines.emplace_back(false, "eeee ffff");
  lines.emplace_back(false, "NEXT PARA");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 9;

  EXPECT_TRUE(ed.del());

  // Everything from "Short one" through "eeee ffff" is now one paragraph,
  // rewrapped at 20 columns, and "NEXT PARA" stays its own paragraph.
  const auto texts = all_line_texts(ed);
  std::string para;
  int next_para = -1;
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), 20) << dump_lines(ed);
    if (line_text(ed.line(i)) == "NEXT PARA") {
      next_para = i;
    }
  }
  ASSERT_GT(next_para, 0) << dump_lines(ed);
  for (int i = 0; i < next_para; i++) {
    para += line_text(ed.line(i));
    if (i < next_para - 1) {
      EXPECT_TRUE(ed.line(i).wrapped()) << dump_lines(ed);
    }
  }
  EXPECT_FALSE(ed.line(next_para - 1).wrapped()) << dump_lines(ed);
  EXPECT_EQ("Short one aaaa bbbb cccc dddd eeee ffff", para) << dump_lines(ed);
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(9, ed.cx);
}

TEST_F(FsedModelWithViewTest, DeleteEol_SoftWrap_DeletesFirstCharOfContinuation) {
  ed.set_max_line_len(20);
  add("12345 12345 12345 XXXYY");
  ASSERT_GE(wwiv::stl::size_int(ed), 2);
  ASSERT_TRUE(ed.line(0).wrapped());
  while (ed.curli > 0) {
    ed.cursor_up();
  }
  ed.cursor_end();
  const auto first = line_text(ed.line(0));
  const auto cont = line_text(ed.line(1));
  ASSERT_FALSE(cont.empty());
  const int end_cx = wwiv::stl::size_int(ed.line(0));
  EXPECT_EQ(end_cx, ed.cx);

  EXPECT_TRUE(ed.del());

  EXPECT_EQ(0, ed.curli) << dump_lines(ed);
  const auto after = joined_text(ed);
  EXPECT_EQ(first + cont.substr(1), after) << dump_lines(ed);
  EXPECT_TRUE(ed.line(0).wrapped() || wwiv::stl::size_int(ed) == 1) << dump_lines(ed);
  // The cursor stays at the join point, after the last character of the
  // wrapped line.
  EXPECT_EQ(end_cx, ed.cx) << dump_lines(ed);
}

TEST_F(FsedModelWithViewTest, DeleteEol_SoftWrap_TrailingSpaceKeepsWordBoundary) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "aaaa bbbb cccc ");
  lines.emplace_back(true, "dddd eeee ffff ");
  lines.emplace_back(false, "gggg");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cursor_end();

  EXPECT_TRUE(ed.del());

  // 'd' of "dddd" is deleted; the space before it stays, so no words glue.
  EXPECT_EQ("aaaa bbbb cccc ddd eeee ffff gggg", joined_text(ed)) << dump_lines(ed);
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(15, ed.cx);
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_LE(wwiv::stl::size_int(ed.line(i)), 20) << dump_lines(ed);
  }
}

TEST_F(FsedModelWithViewTest, DeleteEol_SoftWrap_SingleCharContinuation_NoStaleWrap) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "aaaa bbbb cccc ");
  lines.emplace_back(false, "d");
  lines.emplace_back(false, "NEXT PARA");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cursor_end();

  EXPECT_TRUE(ed.del());

  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("aaaa bbbb cccc ", line_text(ed.line(0)));
  EXPECT_FALSE(ed.line(0).wrapped()) << dump_lines(ed);
  EXPECT_EQ("NEXT PARA", line_text(ed.line(1)));
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(15, ed.cx);
}

TEST_F(FsedModelWithViewTest, DeleteRight_EolJoin_RedrawsToEof) {
  ed.set_max_line_len(40);
  add("Hello\nWorld\nAgain");
  ed.cursor_up();
  ed.cursor_up();
  ed.cursor_end();
  ASSERT_EQ(0, ed.curli);
  RangeLog log;
  log.attach(ed);

  EXPECT_TRUE(ed.delete_right());

  EXPECT_EQ("Hello World", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("Again", line_text(ed.line(1)));
  EXPECT_EQ(5, ed.cx);
  ASSERT_FALSE(log.ranges.empty());
  // The last redraw request must still cover the lines that moved up.
  const auto& last = log.ranges.back();
  EXPECT_GE(last.end.line, wwiv::stl::size_int(ed) - 1);
}

TEST_F(FsedModelWithViewTest, DeleteRight_MidLine_StillRedrawsToEol) {
  add("Hello\nWorld");
  ed.cursor_up();
  ed.cursor_home();
  RangeLog log;
  log.attach(ed);

  EXPECT_TRUE(ed.delete_right());

  EXPECT_EQ("ello", line_text(ed.line(0)));
  ASSERT_FALSE(log.ranges.empty());
  EXPECT_EQ(0, log.ranges.back().end.line);
}

// Delete at the end of the last line of a soft-wrapped paragraph, with the
// next paragraph right below, joins that paragraph and rewraps the result.
TEST_F(FsedModelWithViewTest, DeleteEol_EndOfWrappedParagraph_JoinsNextParagraph) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "aaaa bbbb cccc ");
  lines.emplace_back(false, "dddd");
  lines.emplace_back(false, "eeee ffff");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cursor_end();
  ASSERT_EQ(4, ed.cx);

  EXPECT_TRUE(ed.del());

  // "dddd" fits after "cccc ", so it moves up.  The cursor stays at the
  // join point, right after "dddd", which is now on line 0.
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("aaaa bbbb cccc dddd ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_TRUE(ed.line(0).wrapped()) << dump_lines(ed);
  EXPECT_EQ("eeee ffff", line_text(ed.line(1))) << dump_lines(ed);
  EXPECT_FALSE(ed.line(1).wrapped()) << dump_lines(ed);
  EXPECT_EQ(0, ed.curli) << dump_lines(ed);
  EXPECT_EQ(static_cast<int>(std::string("aaaa bbbb cccc dddd").size()), ed.cx) << dump_lines(ed);
}

// Colors travel with their characters when the next line comes up.
TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_KeepsColors) {
  ed.set_max_line_len(40);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "\x3"
                            "1Red");
  lines.emplace_back(false, "\x3"
                            "2Blue");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cursor_end();

  EXPECT_TRUE(ed.del());

  ASSERT_EQ(1, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("Red Blue", line_text(ed.line(0)));
  const auto& cells = ed.line(0).cells();
  ASSERT_EQ(8u, cells.size());
  EXPECT_EQ(1, cells[0].wwiv_color);
  EXPECT_EQ(1, cells[2].wwiv_color);
  EXPECT_EQ(2, cells[4].wwiv_color);
  EXPECT_EQ(2, cells[7].wwiv_color);
  EXPECT_EQ(3, ed.cx);
}

// An empty line followed by a blank line: the empty current line goes away
// and the blank line moves up.
TEST_F(FsedModelWithViewTest, DeleteEol_EmptyCurrentLine_BeforeBlankLine) {
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "Top");
  lines.emplace_back(false, "");
  lines.emplace_back(false, "");
  lines.emplace_back(false, "Bottom");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 0;

  EXPECT_TRUE(ed.del());

  ASSERT_EQ(3, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("Top", line_text(ed.line(0)));
  EXPECT_EQ("", line_text(ed.line(1)));
  EXPECT_EQ("Bottom", line_text(ed.line(2)));
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(0, ed.cx);
}

// Delete at the end of a line whose next line is the last, blank line
// removes that blank line.
TEST_F(FsedModelWithViewTest, DeleteEol_BlankLastLine_RemovesIt) {
  add("Hello\n");
  ed.cursor_up();
  ed.cursor_end();
  ASSERT_EQ(0, ed.curli);
  ASSERT_EQ(2, wwiv::stl::size_int(ed));

  EXPECT_TRUE(ed.del());

  EXPECT_EQ(1, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("Hello", line_text(ed.line(0)));
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(5, ed.cx);
  EXPECT_FALSE(ed.del());
}

// ---------------------------------------------------------------------------
// Review fixes for Delete at the end of a line (#1849).
// ---------------------------------------------------------------------------

// Two full-width hard-broken lines that cannot be joined without needing a
// third line, in a message limited to two lines.  The Delete has to fail and
// leave everything as it was, including the wrap flag.
TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_ReflowFails_RestoresState) {
  wwiv::fsed::FsedModel small{2};
  small.set_view(std::make_shared<FakeView>());
  small.set_max_line_len(10);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "aaaaaaaaaa");
  lines.emplace_back(false, "bbbbbbbbbb");
  ASSERT_TRUE(small.set_lines(std::move(lines)));
  small.curli = 0;
  small.cx = 10;

  EXPECT_FALSE(small.del());

  ASSERT_EQ(2, wwiv::stl::size_int(small)) << dump_lines(small);
  EXPECT_EQ("aaaaaaaaaa", line_text(small.line(0)));
  EXPECT_EQ("bbbbbbbbbb", line_text(small.line(1)));
  EXPECT_FALSE(small.line(0).wrapped()) << dump_lines(small);
  EXPECT_FALSE(small.line(1).wrapped()) << dump_lines(small);
  EXPECT_EQ(0, small.curli);
  EXPECT_EQ(10, small.cx);

  // The stale wrap flag used to send the next Delete down the soft-wrap path,
  // which removed the first character of the next line.
  EXPECT_FALSE(small.del());
  ASSERT_EQ(2, wwiv::stl::size_int(small)) << dump_lines(small);
  EXPECT_EQ("aaaaaaaaaa", line_text(small.line(0)));
  EXPECT_EQ("bbbbbbbbbb", line_text(small.line(1)));
  EXPECT_FALSE(small.line(0).wrapped()) << dump_lines(small);
  EXPECT_EQ(0, small.curli);
  EXPECT_EQ(10, small.cx);
}

// A failed Delete must not add the separating space either, and must keep
// the current line's active color.
TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_ReflowFails_DoesNotKeepSpaceOrColor) {
  wwiv::fsed::FsedModel small{2};
  small.set_view(std::make_shared<FakeView>());
  small.set_max_line_len(10);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "\x3"
                            "1aaaa bbbb cccc");
  lines.emplace_back(false, "\x3"
                            "2dddd eeee ffff");
  ASSERT_TRUE(small.set_lines(std::move(lines)));
  small.curli = 0;
  small.cx = 14;
  ASSERT_EQ(1, small.curline().wwiv_color());

  EXPECT_FALSE(small.del());

  ASSERT_EQ(2, wwiv::stl::size_int(small)) << dump_lines(small);
  EXPECT_EQ("aaaa bbbb cccc", line_text(small.line(0)));
  EXPECT_EQ("dddd eeee ffff", line_text(small.line(1)));
  EXPECT_FALSE(small.line(0).wrapped());
  EXPECT_EQ(1, small.curline().wwiv_color());
  EXPECT_EQ(14, small.cx);
}

// The soft-wrap path can fail the same way when the paragraph is wider than
// the editor, and the continuation line is dropped before the reflow.
TEST_F(FsedModelWithViewTest, DeleteEol_SoftWrap_ReflowFails_RestoresDroppedLine) {
  wwiv::fsed::FsedModel small{2};
  small.set_view(std::make_shared<FakeView>());
  small.set_max_line_len(10);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "aaaa bbbb cccc dddd eeee ffff ");
  lines.emplace_back(false, "x");
  ASSERT_TRUE(small.set_lines(std::move(lines)));
  small.curli = 0;
  small.cx = 30;

  EXPECT_FALSE(small.del());

  ASSERT_EQ(2, wwiv::stl::size_int(small)) << dump_lines(small);
  EXPECT_EQ("aaaa bbbb cccc dddd eeee ffff ", line_text(small.line(0)));
  EXPECT_TRUE(small.line(0).wrapped()) << dump_lines(small);
  EXPECT_EQ("x", line_text(small.line(1)));
  EXPECT_FALSE(small.line(1).wrapped());
  EXPECT_EQ(0, small.curli);
  EXPECT_EQ(30, small.cx);

  // Trying again fails the same way and still deletes nothing.
  EXPECT_FALSE(small.del());
  ASSERT_EQ(2, wwiv::stl::size_int(small)) << dump_lines(small);
  EXPECT_EQ("x", line_text(small.line(1)));
}

TEST_F(FsedModelWithViewTest, DeleteEol_SoftWrap_ReflowFails_RestoresNextLine) {
  wwiv::fsed::FsedModel small{2};
  small.set_view(std::make_shared<FakeView>());
  small.set_max_line_len(10);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "aaaa bbbb cccc dddd eeee ffff ");
  lines.emplace_back(false, "xyz");
  ASSERT_TRUE(small.set_lines(std::move(lines)));
  small.curli = 0;
  small.cx = 30;

  EXPECT_FALSE(small.del());

  ASSERT_EQ(2, wwiv::stl::size_int(small)) << dump_lines(small);
  EXPECT_EQ("aaaa bbbb cccc dddd eeee ffff ", line_text(small.line(0)));
  EXPECT_TRUE(small.line(0).wrapped()) << dump_lines(small);
  EXPECT_EQ("xyz", line_text(small.line(1)));
  EXPECT_EQ(0, small.curli);
  EXPECT_EQ(30, small.cx);
}

// A successful Delete at the limit still works when the paragraph fits.
TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_AtMaxli_StillJoinsWhenItFits) {
  wwiv::fsed::FsedModel small{2};
  small.set_view(std::make_shared<FakeView>());
  small.set_max_line_len(40);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "Hello");
  lines.emplace_back(false, "World");
  ASSERT_TRUE(small.set_lines(std::move(lines)));
  small.curli = 0;
  small.cx = 5;

  EXPECT_TRUE(small.del());

  ASSERT_EQ(1, wwiv::stl::size_int(small)) << dump_lines(small);
  EXPECT_EQ("Hello World", line_text(small.line(0)));
  EXPECT_EQ(5, small.cx);
}

// A long word that was split at the right edge has no space where it
// split.  Delete at the end of the first piece removes the first character
// of the next piece and must not put a space inside the word.
TEST_F(FsedModelWithViewTest, DeleteEol_SoftWrap_LongWordSplit_NoSpaceInserted) {
  ed.set_max_line_len(10);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "abcdefghij");
  lines.emplace_back(false, "klmno");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 10;

  EXPECT_TRUE(ed.del());

  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("abcdefghij", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("lmno", line_text(ed.line(1))) << dump_lines(ed);
  EXPECT_EQ("abcdefghijlmno", joined_text(ed));
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(10, ed.cx);
}

// Plain reflow, with no Delete involved, leaves a long split word alone too.
TEST_F(FsedModelWithViewTest, Add_LongWordSplit_NoSpaceInserted) {
  ed.set_max_line_len(10);
  add("abcdefghijklmnopqrstuvwxy");

  EXPECT_EQ("abcdefghijklmnopqrstuvwxy", joined_text(ed)) << dump_lines(ed);
}

// Backspace at the start of a continuation line reflows without gluing a
// space into a long word that was split at the right edge.
TEST_F(FsedModelWithViewTest, Bs_AtContinuationOfLongWordSplit_NoSpaceInserted) {
  ed.set_max_line_len(10);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "abcdefghij");
  lines.emplace_back(false, "klmno");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 0;

  EXPECT_TRUE(ed.bs());

  EXPECT_EQ("abcdefghijklmno", joined_text(ed)) << dump_lines(ed);
}

// Classic WWIV saves a soft wrap as "word\x01" with no trailing space, so two
// short words on wrapped lines must still get their space back on reflow.
TEST_F(FsedModelWithViewTest, Bs_AtContinuationOfWrappedWords_KeepsWordsApart) {
  ed.set_max_line_len(40);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "Hello");
  lines.emplace_back(false, "World");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 0;

  EXPECT_TRUE(ed.bs());

  EXPECT_EQ("Hello World", joined_text(ed)) << dump_lines(ed);
}

// A hard break between two words still gets exactly one separating space,
// and the soft wraps in the rest of the paragraph get none.
TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_AddsOneSpaceOnly) {
  ed.set_max_line_len(40);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "one");
  lines.emplace_back(true, "two ");
  lines.emplace_back(false, "three");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 3;

  EXPECT_TRUE(ed.del());

  ASSERT_EQ(1, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("one two three", line_text(ed.line(0)));
  EXPECT_EQ(3, ed.cx);
}

TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_TrailingSpaceOnly_AddsNoSecondSpace) {
  ed.set_max_line_len(40);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "one ");
  lines.emplace_back(false, "two");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 4;

  EXPECT_TRUE(ed.del());

  EXPECT_EQ("one two", line_text(ed.line(0))) << dump_lines(ed);
}

TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_LeadingSpaceOnly_AddsNoSecondSpace) {
  ed.set_max_line_len(40);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "one");
  lines.emplace_back(false, " two");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 3;

  EXPECT_TRUE(ed.del());

  EXPECT_EQ("one two", line_text(ed.line(0))) << dump_lines(ed);
}

// Reflow can change lines above the cursor when they have room to spare, for
// example a message that was wrapped narrower than the editor is now.  The
// redraw has to start at the first line of the paragraph.
static std::vector<wwiv::fsed::line_t> narrow_wrapped_paragraph() {
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "aa ");
  lines.emplace_back(true, "bbbb cccc dddd eeee ");
  lines.emplace_back(false, "ffff");
  lines.emplace_back(false, "gggg");
  return lines;
}

TEST_F(FsedModelWithViewTest, DeleteEol_Reflow_RedrawsFromParagraphStart) {
  ed.set_max_line_len(20);
  ed.set_lines(narrow_wrapped_paragraph());
  ed.curli = 2;
  ed.cx = 4;
  RangeLog log;
  log.attach(ed);

  EXPECT_TRUE(ed.del());

  // The words moved up into line 0, which sits above the cursor.
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("aa bbbb cccc dddd ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("eeee ffff gggg", line_text(ed.line(1))) << dump_lines(ed);
  EXPECT_EQ(1, ed.curli) << dump_lines(ed);
  ASSERT_FALSE(log.ranges.empty());
  const auto& last = log.ranges.back();
  EXPECT_EQ(0, last.start.line);
  EXPECT_GE(last.end.line, wwiv::stl::size_int(ed) - 1);
}

TEST_F(FsedModelWithViewTest, Add_Reflow_RedrawsFromParagraphStart) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "aa ");
  lines.emplace_back(true, "bbbb cccc dddd eeee ");
  lines.emplace_back(false, "ffff");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 20;
  RangeLog log;
  log.attach(ed);

  EXPECT_EQ(wwiv::fsed::editor_add_result_t::wrapped, ed.add('x'));

  EXPECT_EQ("aa bbbb cccc dddd ", line_text(ed.line(0))) << dump_lines(ed);
  ASSERT_FALSE(log.ranges.empty());
  EXPECT_EQ(0, log.ranges.back().start.line);
}

TEST_F(FsedModelWithViewTest, Bs_Reflow_RedrawsFromParagraphStart) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "aa ");
  lines.emplace_back(true, "bbbb cccc dddd eeee ");
  lines.emplace_back(false, "ffff");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 20;
  RangeLog log;
  log.attach(ed);

  EXPECT_TRUE(ed.bs());

  EXPECT_EQ("aa bbbb cccc dddd ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ(1, ed.curli) << dump_lines(ed);
  ASSERT_FALSE(log.ranges.empty());
  EXPECT_EQ(0, log.ranges.back().start.line);
}

// Joining Red (color 1) to Blue (color 2): the next typed character still
// gets the color that was active before the Delete.
TEST_F(FsedModelWithViewTest, DeleteEol_HardBreak_KeepsActiveTypingColor) {
  ed.set_max_line_len(40);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(false, "\x3"
                            "1Red");
  lines.emplace_back(false, "\x3"
                            "2Blue");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cursor_end();
  ASSERT_EQ(1, ed.curline().wwiv_color());

  EXPECT_TRUE(ed.del());

  EXPECT_EQ("Red Blue", line_text(ed.line(0)));
  EXPECT_EQ(1, ed.curline().wwiv_color());
  EXPECT_EQ(3, ed.cx);

  ed.add('!');

  const auto& cells = ed.line(0).cells();
  ASSERT_EQ(9u, cells.size());
  EXPECT_EQ('!', cells[3].ch);
  EXPECT_EQ(1, cells[3].wwiv_color);
  // The joined text keeps its own colors.
  EXPECT_EQ(2, cells[5].wwiv_color);
}

TEST_F(FsedModelWithViewTest, DeleteEol_SoftWrap_KeepsActiveTypingColor) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "\x3"
                           "1Red ");
  lines.emplace_back(false, "\x3"
                            "2xBlue");
  ed.set_lines(std::move(lines));
  ed.curli = 0;
  ed.cx = 4;
  ASSERT_EQ(1, ed.curline().wwiv_color());

  EXPECT_TRUE(ed.del());

  EXPECT_EQ("Red Blue", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ(1, ed.curline().wwiv_color());
  EXPECT_EQ(2, ed.line(0).cells().back().wwiv_color);
}

// Ctrl-K at column 0 of a soft-wrapped continuation line empties that line
// and clears its own wrap flag, but the line above keeps wrapped() == true.
// Deleting the now-empty line must clear that leftover flag, or the line
// that moves up (the next paragraph) gets joined to the paragraph above on
// the next reflow or when saving with to_lines(true).
TEST_F(FsedModelWithViewTest, DeleteEol_EmptyContinuationAfterCtrlK_DoesNotMergeNextParagraph) {
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "First paragraph wraps here ");
  lines.emplace_back(false, "onto the next line");
  lines.emplace_back(false, "Second paragraph");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 0;

  // Ctrl-K empties the continuation line.
  EXPECT_TRUE(ed.delete_to_eol());
  ASSERT_EQ(3, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("", line_text(ed.line(1))) << dump_lines(ed);
  ASSERT_TRUE(ed.line(0).wrapped()) << dump_lines(ed);

  // Delete on the now-empty line.
  EXPECT_TRUE(ed.del());

  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(0, ed.cx);
  EXPECT_EQ("First paragraph wraps here ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("Second paragraph", line_text(ed.line(1))) << dump_lines(ed);
  EXPECT_FALSE(ed.line(ed.curli - 1).wrapped()) << dump_lines(ed);

  // Saving with the wrap markers must keep the two paragraphs apart.
  const auto saved = ed.to_lines(true);
  ASSERT_EQ(2u, saved.size());
  EXPECT_EQ("First paragraph wraps here ", saved[0]);
  EXPECT_EQ("Second paragraph", saved[1]);

  // A later reflow (typing on the second paragraph) must not pull it up.
  EXPECT_NE(wwiv::fsed::editor_add_result_t::error, ed.add('X'));
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("First paragraph wraps here ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("XSecond paragraph", line_text(ed.line(1))) << dump_lines(ed);
  EXPECT_FALSE(ed.line(0).wrapped()) << dump_lines(ed);
}

TEST_F(FsedModelWithViewTest, CursorTo_ClampsToLineEnd) {
  add("Hello\nWorld wide\nX");
  EXPECT_TRUE(ed.cursor_to(0, 3));
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(3, ed.cx);
  EXPECT_EQ(0, ed.cy);

  // Past the end of a short line: lands at its end, like cursor_down.
  EXPECT_TRUE(ed.cursor_to(0, 40));
  EXPECT_EQ(5, ed.cx);

  EXPECT_TRUE(ed.cursor_to(1, 6));
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(6, ed.cx);
  EXPECT_EQ(1, ed.cy);

  // Typing goes where the click put the cursor.
  ed.add('!');
  EXPECT_EQ("World !wide", line_text(ed.line(1))) << dump_lines(ed);
}

TEST_F(FsedModelWithViewTest, CursorTo_ClampsLineToDocument) {
  add("One\nTwo");
  EXPECT_TRUE(ed.cursor_to(99, 1));
  EXPECT_EQ(1, ed.curli);
  EXPECT_EQ(1, ed.cx);
  EXPECT_TRUE(ed.cursor_to(-5, -5));
  EXPECT_EQ(0, ed.curli);
  EXPECT_EQ(0, ed.cx);
}

TEST_F(FsedModelWithViewTest, CursorTo_KeepsScrolledViewport) {
  add_test_lines(30);
  // Scroll so line 15 is at the top of the 11-row FakeView.
  view->set_top_line(15);
  EXPECT_TRUE(ed.cursor_to(18, 2));
  EXPECT_EQ(18, ed.curli);
  EXPECT_EQ(15, view->top_line());
  EXPECT_EQ(3, ed.cy);
  EXPECT_EQ(2, ed.cx);
}

// Hyphen wrap: a hyphenated word that does not fit breaks after the in-word
// hyphen instead of moving the whole word down or splitting it mid-word.
TEST_F(FsedModelWithViewTest, HyphenWrap_BreaksAfterInWordHyphen) {
  ed.set_max_line_len(10);
  add("a well-known");

  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("a well-", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("known", line_text(ed.line(1))) << dump_lines(ed);
  EXPECT_TRUE(ed.line(0).wrapped());
  EXPECT_FALSE(ed.line(1).wrapped());
  EXPECT_TRUE(ed.line(0).hyphen_wrapped());
  EXPECT_FALSE(ed.line(1).hyphen_wrapped());
  // Saved with the hyphen-wrap mark (^C^F) before the ^A.
  EXPECT_EQ((std::vector<std::string>{"a well-\x03\x06\x1", "known"}), ed.to_lines(true));
}

// Several hyphens: break after the last in-word hyphen that fits.
TEST_F(FsedModelWithViewTest, HyphenWrap_EndToEnd) {
  ed.set_max_line_len(10);
  add("an end-to-end");

  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("an end-to-", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("end", line_text(ed.line(1))) << dump_lines(ed);
  EXPECT_TRUE(ed.line(0).wrapped());
}

// Deleting earlier text pulls "known" back up, and the hyphen wrap must not
// turn into "well- known".
TEST_F(FsedModelWithViewTest, HyphenWrap_ReflowBackKeepsHyphenatedWord) {
  ed.set_max_line_len(10);
  add("a well-known");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  ASSERT_EQ("a well-", line_text(ed.line(0))) << dump_lines(ed);

  // Delete the "a " at the start of the paragraph so "well-known" fits.
  ed.curli = 0;
  ed.cx = 0;
  EXPECT_TRUE(ed.del());
  EXPECT_TRUE(ed.del());

  EXPECT_EQ("well-known", joined_text(ed)) << dump_lines(ed);
  ASSERT_EQ(1, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("well-known", line_text(ed.line(0))) << dump_lines(ed);
}

// Backspace at the start of the continuation rejoins without a space too.
TEST_F(FsedModelWithViewTest, HyphenWrap_BackspaceAtContinuationKeepsWord) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "a well-");
  lines.back().hyphen_wrapped(true);
  lines.emplace_back(false, "known");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 0;

  EXPECT_TRUE(ed.bs());

  EXPECT_EQ("a well-known", joined_text(ed)) << dump_lines(ed);
}

// A leading hyphen ("-flag", "-5") is not a break point: the word moves down
// whole, wrapping at the space before it.
TEST_F(FsedModelWithViewTest, HyphenWrap_LeadingHyphenStaysTogether) {
  ed.set_max_line_len(10);
  add("options -flag");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("options ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("-flag", line_text(ed.line(1))) << dump_lines(ed);

  ed = wwiv::fsed::FsedModel(255);
  ed.set_view(view);
  ed.set_max_line_len(8);
  add("values -5x");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("values ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("-5x", line_text(ed.line(1))) << dump_lines(ed);
}

// A double hyphen is not split after its first '-' (which would start the
// next line with '-') or after its second.
TEST_F(FsedModelWithViewTest, HyphenWrap_DoubleHyphenNotSplit) {
  ed.set_max_line_len(10);
  add("word word--word");

  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("word ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("word--word", line_text(ed.line(1))) << dump_lines(ed);
}

// Other punctuation is not a break point: "and/or" moves down whole.
TEST_F(FsedModelWithViewTest, HyphenWrap_SlashNotABreakPoint) {
  ed.set_max_line_len(10);
  add("this and/or");

  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("this ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("and/or", line_text(ed.line(1))) << dump_lines(ed);
}

// to_lines(false) joins a hyphen wrap without a space, but still puts a
// space back at a character wrap that is not after a hyphen.
TEST_F(FsedModelWithViewTest, HyphenWrap_ToLinesJoinsWithoutSpace) {
  wwiv::fsed::FsedModel model(10);
  model.emplace_back({true, "a well-"});
  model.line(0).hyphen_wrapped(true);
  model.emplace_back({false, "known"});
  EXPECT_EQ((std::vector<std::string>{"a well-known"}), model.to_lines(false));

  wwiv::fsed::FsedModel split(10);
  split.emplace_back({true, "hello"});
  split.emplace_back({false, "world"});
  EXPECT_EQ((std::vector<std::string>{"hello world"}), split.to_lines(false));
}

// Finding 2: wrap_take always advances by at least one character, even if the
// width is zero or negative.
TEST(FsedWrapTakeTest, NonPositiveWidthStillAdvances) {
  wwiv::fsed::line_t line(false, "well-known words");
  const auto& cells = line.cells();
  for (const auto width : {0, -1, -10}) {
    for (auto pos = 0; pos < wwiv::stl::size_int(cells); pos++) {
      const auto take = wwiv::fsed::wrap_take(cells, pos, width);
      EXPECT_GE(take, 1) << "width " << width << " pos " << pos;
      EXPECT_LE(take, wwiv::stl::size_int(cells) - pos);
    }
  }
  EXPECT_EQ(0, wwiv::fsed::wrap_take(cells, wwiv::stl::size_int(cells), 0));
}

// Finding 3: colored text across a hyphen wrap joins without a space in
// to_lines(false), even though the colored text ends with a ^C0 reset.
TEST_F(FsedModelWithViewTest, HyphenWrap_ToLinesColoredJoinsWithoutSpace) {
  wwiv::fsed::FsedModel model(10);
  model.emplace_back({true, "\x3"
                            "1a well-"});
  model.line(0).hyphen_wrapped(true);
  model.emplace_back({false, "\x3"
                             "1known"});
  const auto joined = model.to_lines(false);
  ASSERT_EQ(1u, joined.size());
  EXPECT_EQ(std::string::npos, joined.front().find("- ")) << joined.front();
  EXPECT_NE(std::string::npos, joined.front().find("well-")) << joined.front();
  EXPECT_NE(std::string::npos, joined.front().find("known")) << joined.front();
  std::string plain;
  for (size_t i = 0; i < joined.front().size(); i++) {
    if (joined.front()[i] == '\x3') {
      i++;
      continue;
    }
    plain.push_back(joined.front()[i]);
  }
  EXPECT_EQ("a well-known", plain);
}

// Finding 4: "well-" followed by a continuation starting with '-' is not one
// hyphenated word, so the space stays, as in the message reader.
TEST_F(FsedModelWithViewTest, HyphenWrap_NextLineStartsWithHyphenKeepsSpace) {
  wwiv::fsed::FsedModel model(20);
  model.emplace_back({true, "a well-"});
  model.emplace_back({false, "-known"});
  EXPECT_EQ((std::vector<std::string>{"a well- -known"}), model.to_lines(false));

  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "a well-");
  lines.emplace_back(false, "-known");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 0;
  EXPECT_TRUE(ed.bs());
  EXPECT_EQ("a well- -known", joined_text(ed)) << dump_lines(ed);
}

// Finding 5: a hyphen followed by a space ("item- value") is not a break
// point; the line breaks after the space, so "value" has no leading space.
TEST_F(FsedModelWithViewTest, HyphenWrap_HyphenBeforeSpaceBreaksAtSpace) {
  // Width 9 holds exactly "see item-", so the space after the hyphen is the
  // first character that does not fit.
  ed.set_max_line_len(9);
  add("see item- value");

  // "item- value" is wider than 9, so it breaks again after "item- ".
  ASSERT_EQ(3, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("see ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("item- ", line_text(ed.line(1))) << dump_lines(ed);
  EXPECT_EQ("value", line_text(ed.line(2))) << dump_lines(ed);
  for (int i = 1; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_NE(' ', line_text(ed.line(i)).front()) << dump_lines(ed);
  }
  EXPECT_EQ("see item- value", joined_text(ed)) << dump_lines(ed);
}

// ---------------------------------------------------------------------------
// Review follow-ups (Rushfan's 5 points on 53359f204).

// Point 1: backspacing over the hyphen of a hyphen wrap joins with no space.
TEST_F(FsedModelWithViewTest, HyphenWrap_BackspaceOverHyphenJoinsWithoutSpace) {
  ed.set_max_line_len(10);
  add("a well-known");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  ASSERT_EQ("a well-", line_text(ed.line(0))) << dump_lines(ed);
  ASSERT_TRUE(ed.line(0).hyphen_wrapped());

  // Cursor right after the hyphen, then Backspace.
  ed.curli = 0;
  ed.cx = 7;
  EXPECT_TRUE(ed.bs());

  EXPECT_EQ("a wellknown", joined_text(ed)) << dump_lines(ed);
}

// Point 1: typing after the hyphen of a hyphen wrap inserts no space.
TEST_F(FsedModelWithViewTest, HyphenWrap_TypingAfterHyphenJoinsWithoutSpace) {
  ed.set_max_line_len(10);
  add("a well-known");
  ASSERT_EQ("a well-", line_text(ed.line(0))) << dump_lines(ed);

  ed.curli = 0;
  ed.cx = 7;
  EXPECT_EQ(wwiv::fsed::editor_add_result_t::wrapped, ed.add('x'));

  EXPECT_EQ("a well-xknown", joined_text(ed)) << dump_lines(ed);
  EXPECT_EQ("a well-xknown", ed.to_lines(false).front()) << dump_lines(ed);
}

// Point 1: Delete at the end of a hyphen-wrapped line deletes the first
// character of the continuation and still joins with no space.
TEST_F(FsedModelWithViewTest, HyphenWrap_DeleteAtEndKeepsJoin) {
  ed.set_max_line_len(10);
  add("a well-known");
  ASSERT_EQ("a well-", line_text(ed.line(0))) << dump_lines(ed);
  ed.curli = 0;
  ed.cx = 7;
  EXPECT_TRUE(ed.del());
  EXPECT_EQ("a well-nown", joined_text(ed)) << dump_lines(ed);
}

// A hyphen wrap saved and loaded again keeps its mark, so editing it later
// still joins with no space.
TEST_F(FsedModelWithViewTest, HyphenWrap_SavedMarkSurvivesReload) {
  ed.set_max_line_len(10);
  add("a well-known");
  const auto saved = ed.to_lines(true);
  ASSERT_EQ((std::vector<std::string>{"a well-\x03\x06\x01", "known"}), saved);

  wwiv::fsed::FsedModel reloaded(255);
  reloaded.set_view(view);
  reloaded.set_max_line_len(10);
  for (const auto& l : saved) {
    reloaded.emplace_back(wwiv::fsed::line_from_saved_text(l));
  }
  ASSERT_EQ(2, wwiv::stl::size_int(reloaded));
  EXPECT_TRUE(reloaded.line(0).wrapped());
  EXPECT_TRUE(reloaded.line(0).hyphen_wrapped());
  EXPECT_EQ("a well-", line_text(reloaded.line(0)));
  EXPECT_EQ(saved, reloaded.to_lines(true));

  reloaded.curli = 0;
  reloaded.cx = 7;
  EXPECT_TRUE(reloaded.bs());
  EXPECT_EQ("a wellknown", joined_text(reloaded)) << dump_lines(reloaded);
}

// An older post with no mark loads without the hyphen mark, and joins with a
// space, as it always did.
TEST(FsedSavedTextTest, UnmarkedSoftWrapLoadsWithoutHyphenMark) {
  const auto l = wwiv::fsed::line_from_saved_text("both pre-\x01");
  EXPECT_TRUE(l.wrapped());
  EXPECT_FALSE(l.hyphen_wrapped());
  EXPECT_EQ("both pre-", line_text(l));

  const auto h = wwiv::fsed::line_from_saved_text("well-\x03\x06\x01");
  EXPECT_TRUE(h.wrapped());
  EXPECT_TRUE(h.hyphen_wrapped());
  EXPECT_EQ("well-", line_text(h));

  const auto hard = wwiv::fsed::line_from_saved_text("well-");
  EXPECT_FALSE(hard.wrapped());
  EXPECT_FALSE(hard.hyphen_wrapped());
}

// Point 2 (editor): an older post saved without the trailing space, wrapped
// after a hyphen at a space ("both pre-" / "and post-war"), keeps its space.
TEST_F(FsedModelWithViewTest, HyphenWrap_OldUnmarkedHyphenLineKeepsSpace) {
  ed.set_max_line_len(20);
  std::vector<wwiv::fsed::line_t> lines;
  lines.emplace_back(true, "both pre-");
  lines.emplace_back(false, "and post-war");
  ed.set_lines(std::move(lines));
  ed.curli = 1;
  ed.cx = 0;
  EXPECT_TRUE(ed.bs());
  EXPECT_EQ("both pre- and post-war", joined_text(ed)) << dump_lines(ed);
}

// Point 3: punctuation before the hyphen is not an in-word hyphen.
TEST_F(FsedModelWithViewTest, HyphenWrap_PunctuationBeforeHyphenNotSplit) {
  ed.set_max_line_len(10);
  add("smile :-) here");
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_NE("smile :-", line_text(ed.line(i))) << dump_lines(ed);
  }
  EXPECT_EQ("smile :-) here", joined_text(ed)) << dump_lines(ed);

  ed = wwiv::fsed::FsedModel(255);
  ed.set_view(view);
  ed.set_max_line_len(8);
  add("abc (-5) def");
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_NE('(', line_text(ed.line(i)).empty() ? ' ' : line_text(ed.line(i)).back())
        << dump_lines(ed);
  }
  EXPECT_EQ("abc (-5) def", joined_text(ed)) << dump_lines(ed);
}

// Point 3: punctuation after the hyphen is not an in-word hyphen.
TEST_F(FsedModelWithViewTest, HyphenWrap_PunctuationAfterHyphenNotSplit) {
  EXPECT_FALSE(wwiv::fsed::is_hyphen_break(4, 6, [](int i) { return std::string("word-.")[i]; }));
  EXPECT_FALSE(wwiv::fsed::is_hyphen_break(1, 3, [](int i) { return std::string(":-)")[i]; }));
  EXPECT_FALSE(wwiv::fsed::is_hyphen_break(1, 4, [](int i) { return std::string("(-5)")[i]; }));
  EXPECT_TRUE(wwiv::fsed::is_hyphen_break(4, 10, [](int i) { return std::string("well-known")[i]; }));
  // A hyphen at the very end has no next character to check.
  EXPECT_TRUE(wwiv::fsed::is_hyphen_break(4, 5, [](int i) { return std::string("well-")[i]; }));
  // Digits count.
  EXPECT_TRUE(wwiv::fsed::is_hyphen_break(5, 8, [](int i) { return std::string("COVID-19")[i]; }));
}

// Point 3: CP437 accented letters count as letters; currency symbols do not.
TEST(FsedHyphenBreakTest, Cp437Letters) {
  const auto brk = [](const std::string& s, int i) {
    return wwiv::fsed::is_hyphen_break(i, wwiv::stl::size_int(s), [&](int k) { return s[k]; });
  };
  // 0x82 = e-acute, 0xA4 = n-tilde, 0xE1 = sharp s, 0x9A = U-umlaut.
  EXPECT_TRUE(brk("caf\x82-bar", 4));
  EXPECT_TRUE(brk("ab-\xa4x", 2));
  EXPECT_TRUE(brk("stra\xe1-e", 5));
  EXPECT_TRUE(brk("\x9a-boot", 1));
  // 0x9B = cent sign, 0xA6 = feminine ordinal: not letters.
  EXPECT_FALSE(brk("ab\x9b-cd", 3));
  EXPECT_FALSE(brk("ab-\xa6" "c", 2));
}

// Point 4: URLs, paths, file names, and options are not broken at a hyphen.
TEST(FsedHyphenBreakTest, UrlsPathsAndOptionsStayTogether) {
  const auto any_break = [](const std::string& s) {
    for (auto i = 0; i < wwiv::stl::size_int(s); i++) {
      if (wwiv::fsed::is_hyphen_break(i, wwiv::stl::size_int(s), [&](int k) { return s[k]; })) {
        return true;
      }
    }
    return false;
  };
  EXPECT_FALSE(any_break("https://example.com/my-long-page"));
  EXPECT_FALSE(any_break("www.my-site.example"));
  EXPECT_FALSE(any_break("WWW.MY-SITE"));
  EXPECT_FALSE(any_break("--dry-run"));
  EXPECT_FALSE(any_break("-my-option"));
  EXPECT_FALSE(any_break("/usr/share/my-file"));
  EXPECT_FALSE(any_break("C:\\dir\\my-file"));
  EXPECT_FALSE(any_break("my-file.txt"));
  EXPECT_FALSE(any_break("my-host.example"));
  EXPECT_FALSE(any_break("some-user@example"));
  EXPECT_FALSE(any_break("my_long-name"));
  // Ordinary hyphenated words, even with sentence punctuation, still break.
  EXPECT_TRUE(any_break("well-known"));
  EXPECT_TRUE(any_break("well-known."));
  EXPECT_TRUE(any_break("well-known,"));
  EXPECT_TRUE(any_break("(well-known)"));
  EXPECT_TRUE(any_break("\"well-known\""));
  EXPECT_TRUE(any_break("end-to-end!"));
}

// Point 4: in the editor, a URL or option moves down whole instead of
// breaking at its hyphen.
TEST_F(FsedModelWithViewTest, HyphenWrap_UrlAndOptionStayTogether) {
  ed.set_max_line_len(20);
  add("see https://example.com/my-long-page");
  ASSERT_GE(wwiv::stl::size_int(ed), 2) << dump_lines(ed);
  EXPECT_EQ("see ", line_text(ed.line(0))) << dump_lines(ed);
  for (int i = 0; i < wwiv::stl::size_int(ed); i++) {
    EXPECT_FALSE(ed.line(i).hyphen_wrapped()) << dump_lines(ed);
  }

  ed = wwiv::fsed::FsedModel(255);
  ed.set_view(view);
  ed.set_max_line_len(10);
  add("use --dry-run");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("use ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("--dry-run", line_text(ed.line(1))) << dump_lines(ed);

  // "well-known." at the margin still breaks after the hyphen.
  ed = wwiv::fsed::FsedModel(255);
  ed.set_view(view);
  ed.set_max_line_len(10);
  add("a well-known.");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("a well-", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_TRUE(ed.line(0).hyphen_wrapped());
  EXPECT_EQ("known.", line_text(ed.line(1))) << dump_lines(ed);
}

// Enter ends the paragraph, so the hyphen mark goes away with the wrap.
TEST_F(FsedModelWithViewTest, HyphenWrap_EnterClearsMark) {
  ed.set_max_line_len(10);
  add("a well-known");
  ASSERT_TRUE(ed.line(0).hyphen_wrapped());
  ed.curli = 0;
  ed.cx = 7;
  EXPECT_TRUE(ed.enter());
  EXPECT_FALSE(ed.line(0).wrapped());
  EXPECT_FALSE(ed.line(0).hyphen_wrapped());
}

// agy finding 2: options wrapped in quotes or grouping characters are not
// broken at their hyphens.
TEST(FsedHyphenBreakTest, QuotedAndGroupedOptionsStayTogether) {
  const auto any_break = [](const std::string& s) {
    for (auto i = 0; i < wwiv::stl::size_int(s); i++) {
      if (wwiv::fsed::is_hyphen_break(i, wwiv::stl::size_int(s), [&](int k) { return s[k]; })) {
        return true;
      }
    }
    return false;
  };
  EXPECT_FALSE(any_break("\"--dry-run\""));
  EXPECT_FALSE(any_break("'--dry-run'"));
  EXPECT_FALSE(any_break("`--dry-run`"));
  EXPECT_FALSE(any_break("(--dry-run)"));
  EXPECT_FALSE(any_break("[--dry-run]"));
  EXPECT_FALSE(any_break("{--dry-run}"));
  EXPECT_FALSE(any_break("<--dry-run>"));
  EXPECT_FALSE(any_break("\"-my-option\","));
  EXPECT_FALSE(any_break("([--dry-run])"));
  // A chunk that is only grouping characters is not an option.
  EXPECT_FALSE(any_break("\"\""));
  // Quoted ordinary words still break at the hyphen.
  EXPECT_TRUE(any_break("\"well-known\""));
  EXPECT_TRUE(any_break("(well-known)"));
}

TEST_F(FsedModelWithViewTest, HyphenWrap_QuotedOptionStaysTogether) {
  ed.set_max_line_len(12);
  add("use \"--dry-run\"");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("use ", line_text(ed.line(0))) << dump_lines(ed);
  EXPECT_EQ("\"--dry-run\"", line_text(ed.line(1))) << dump_lines(ed);

  ed = wwiv::fsed::FsedModel(255);
  ed.set_view(view);
  ed.set_max_line_len(12);
  add("use (--dry-run)");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("(--dry-run)", line_text(ed.line(1))) << dump_lines(ed);

  ed = wwiv::fsed::FsedModel(255);
  ed.set_view(view);
  ed.set_max_line_len(12);
  add("use [--dry-run]");
  ASSERT_EQ(2, wwiv::stl::size_int(ed)) << dump_lines(ed);
  EXPECT_EQ("[--dry-run]", line_text(ed.line(1))) << dump_lines(ed);
}

// agy finding 4: a file saved by FSED with WWIV wrap markers loads back with
// its soft wraps and hyphen-wrap marks, like a message loaded into the editor.
TEST(FsedSavedTextTest, ReadFileKeepsSoftWrapAndHyphenMark) {
  const auto path = std::filesystem::temp_directory_path() / "fsed-read-file-hyphen-test.txt";
  {
    std::ofstream f(path, std::ios::binary);
    f << "a well-\x03\x06\x01\r\nknown\r\nhello\x01\r\nworld\r\n";
  }
  const auto lines = wwiv::fsed::read_file(path, 1000);
  std::filesystem::remove(path);
  ASSERT_EQ(4u, lines.size());
  EXPECT_TRUE(lines[0].wrapped());
  EXPECT_TRUE(lines[0].hyphen_wrapped());
  EXPECT_EQ("a well-", line_text(lines[0]));
  EXPECT_FALSE(lines[1].wrapped());
  EXPECT_TRUE(lines[2].wrapped());
  EXPECT_FALSE(lines[2].hyphen_wrapped());
  EXPECT_FALSE(lines[3].wrapped());
}
