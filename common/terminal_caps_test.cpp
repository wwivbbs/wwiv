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
#include "gtest/gtest.h"

#include "common/terminal_caps.h"
#include <chrono>
#include <string>

using namespace wwiv::common;

namespace {

TerminalCaps CapsFrom(const std::string& replies) {
  return ToTerminalCaps(ParseTerminalReplies(replies));
}

// A terminal that answers queries written to it, as a real one would.
class FakeTerminalIO final : public RemoteIO {
public:
  bool open() override { return true; }
  void close(bool) override {}
  unsigned char getW() override {
    if (pending_.empty()) {
      return 0;
    }
    const auto ch = static_cast<unsigned char>(pending_.front());
    pending_.erase(0, 1);
    return ch;
  }
  bool disconnect() override { return true; }
  void purgeIn() override { pending_.clear(); }
  unsigned int put(unsigned char) override { return 1; }
  unsigned int read(char*, unsigned int) override { return 0; }
  unsigned int write(const char* buffer, unsigned int count, bool) override {
    const std::string s(buffer, count);
    written += s;
    // Answer in the order the queries were sent.
    for (std::string::size_type i = 0; i < s.size(); i++) {
      if (s.compare(i, 3, "\x1b[c") == 0) {
        pending_ += da1_reply;
      } else if (s.compare(i, 5, "\x1b[16t") == 0) {
        pending_ += cell_reply;
      } else if (s.compare(i, 4, "\x1b[6n") == 0) {
        pending_ += "\x1b[24;1R";
      }
    }
    return count;
  }
  bool connected() override { return true; }
  bool incoming() override { return !pending_.empty(); }
  [[nodiscard]] unsigned int GetHandle() const override { return 0; }

  std::string da1_reply;
  std::string cell_reply;
  std::string written;

private:
  std::string pending_;
};

} // namespace

TEST(TerminalCapsTest, XtermJs_ImageAddon) {
  const auto r = ParseTerminalReplies("\x1b[?62;4;9;22c\x1b[24;1R");
  EXPECT_TRUE(r.da1);
  ASSERT_TRUE(r.position.has_value());
  EXPECT_EQ(1, r.position->x);
  EXPECT_EQ(24, r.position->y);
  EXPECT_TRUE(ToTerminalCaps(r).sixel);
}

TEST(TerminalCapsTest, XtermJs_NoAddon) {
  const auto r = ParseTerminalReplies("\x1b[?1;2c\x1b[5;10R");
  EXPECT_TRUE(r.da1);
  EXPECT_FALSE(ToTerminalCaps(r).sixel);
  ASSERT_TRUE(r.position.has_value());
  EXPECT_EQ(10, r.position->x);
  EXPECT_EQ(5, r.position->y);
}

TEST(TerminalCapsTest, Xterm_VT340) {
  EXPECT_TRUE(CapsFrom("\x1b[?63;1;2;4;6;9;15;22c\x1b[1;1R").sixel);
}

TEST(TerminalCapsTest, Mlterm) { EXPECT_TRUE(CapsFrom("\x1b[?63;1;2;3;4;7;29c\x1b[1;1R").sixel); }

TEST(TerminalCapsTest, Foot) { EXPECT_TRUE(CapsFrom("\x1b[?62;4;22c\x1b[1;1R").sixel); }

TEST(TerminalCapsTest, WindowsTerminal) {
  // Windows Terminal 1.22 and later draw Sixel and report 4.
  EXPECT_TRUE(CapsFrom("\x1b[?61;4;6;7;14;21;22;23;24;28;32;42c\x1b[1;1R").sixel);
  // Earlier versions don't.
  EXPECT_FALSE(CapsFrom("\x1b[?61;6;7;14;21;22;23;24;28;32;42c\x1b[1;1R").sixel);
}

TEST(TerminalCapsTest, DeviceClassIsNotAnAttribute) {
  // A VT132 answers with device class 4; that isn't the Sixel attribute.
  EXPECT_FALSE(CapsFrom("\x1b[?4;6c\x1b[1;1R").sixel);
}

TEST(TerminalCapsTest, SyncTerm) {
  const auto r = ParseTerminalReplies("\x1b[=67;84;101;114;109;1;326c\x1b[25;80R");
  EXPECT_FALSE(r.da1);
  EXPECT_EQ(1326, r.cterm_version);
  EXPECT_TRUE(ToTerminalCaps(r).sixel);
  ASSERT_TRUE(r.position.has_value());
  EXPECT_EQ(80, r.position->x);
  EXPECT_EQ(25, r.position->y);
}

TEST(TerminalCapsTest, SyncTerm_FirstSixelVersion) {
  EXPECT_TRUE(CapsFrom("\x1b[=67;84;101;114;109;1;189c").sixel);
  EXPECT_FALSE(CapsFrom("\x1b[=67;84;101;114;109;1;188c").sixel);
}

TEST(TerminalCapsTest, NotCTerm) {
  // Same form, but not "CTerm".
  const auto r = ParseTerminalReplies("\x1b[=1;2;3;4;5;9;999c");
  EXPECT_EQ(0, r.cterm_version);
  EXPECT_FALSE(ToTerminalCaps(r).sixel);
}

TEST(TerminalCapsTest, NoDA1Reply) {
  const auto r = ParseTerminalReplies("\x1b[3;4R");
  EXPECT_FALSE(r.da1);
  EXPECT_EQ(0, r.cterm_version);
  EXPECT_FALSE(ToTerminalCaps(r).sixel);
  ASSERT_TRUE(r.position.has_value());
  EXPECT_EQ(4, r.position->x);
  EXPECT_EQ(3, r.position->y);
}

TEST(TerminalCapsTest, NoReplyAtAll) {
  const auto r = ParseTerminalReplies("");
  EXPECT_FALSE(r.da1);
  EXPECT_FALSE(r.position.has_value());
  EXPECT_FALSE(ToTerminalCaps(r).sixel);
}

TEST(TerminalCapsTest, CutOffReply) {
  const auto r = ParseTerminalReplies("\x1b[?62;4");
  EXPECT_FALSE(r.da1);
  EXPECT_FALSE(ToTerminalCaps(r).sixel);
}

TEST(TerminalCapsTest, JunkAround) {
  const auto r = ParseTerminalReplies("xy\x1bO\x1b[?62;4;22cz\x1b[2;3R");
  EXPECT_TRUE(r.da1);
  EXPECT_TRUE(ToTerminalCaps(r).sixel);
  ASSERT_TRUE(r.position.has_value());
}

TEST(TerminalCapsTest, CellSize) {
  const auto caps = CapsFrom("\x1b[6;16;8t\x1b[1;1R");
  EXPECT_EQ(8, caps.cell_width_px);
  EXPECT_EQ(16, caps.cell_height_px);
}

TEST(TerminalCapsTest, ProbeTerminal_Sixel) {
  FakeTerminalIO io;
  io.da1_reply = "\x1b[?62;4;9;22c";
  const auto r = ProbeTerminal(io, kDA1Query);
  EXPECT_EQ("\x1b[c\x1b[6n", io.written);
  EXPECT_TRUE(r.da1);
  EXPECT_TRUE(ToTerminalCaps(r).sixel);
  ASSERT_TRUE(r.position.has_value());
  EXPECT_EQ(24, r.position->y);
}

TEST(TerminalCapsTest, ProbeTerminal_IgnoresDA1_NoExtraWait) {
  FakeTerminalIO io;
  const auto start = std::chrono::steady_clock::now();
  const auto r = ProbeTerminal(io, kDA1Query);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_FALSE(r.da1);
  EXPECT_FALSE(ToTerminalCaps(r).sixel);
  EXPECT_TRUE(r.position.has_value());
  EXPECT_LT(elapsed, std::chrono::milliseconds(500));
}

TEST(TerminalCapsTest, ProbeTerminal_CellSize) {
  FakeTerminalIO io;
  io.cell_reply = "\x1b[6;20;10t";
  const auto r = ProbeTerminal(io, kCellSizeQuery);
  EXPECT_EQ(10, r.cell_width_px);
  EXPECT_EQ(20, r.cell_height_px);
}

TEST(TerminalCapsTest, FindSixelData) {
  const std::string image = "\x1bPq\"1;1;12;12#0;2;100;0;0#0!12~-#0!12~\x1b\\";
  EXPECT_EQ(image, FindSixelData(image));
  EXPECT_EQ(image, FindSixelData("|01junk\r\n" + image + "\r\n\x1aSAUCE00"));
}

TEST(TerminalCapsTest, FindSixelData_NoImage) {
  EXPECT_TRUE(FindSixelData("").empty());
  EXPECT_TRUE(FindSixelData("hello").empty());
  // No ST at the end.
  EXPECT_TRUE(FindSixelData("\x1bPq#0!12~").empty());
}

TEST(TerminalCapsTest, SixelRasterSize) {
  const auto s = SixelRasterSize("\x1bPq\"1;1;12;10#0!12~\x1b\\");
  ASSERT_TRUE(s.has_value());
  EXPECT_EQ(12, s->width);
  EXPECT_EQ(10, s->height);

  const auto p = SixelRasterSize("\x1bP0;1;0q\"1;1;320;200#0\x1b\\");
  ASSERT_TRUE(p.has_value());
  EXPECT_EQ(320, p->width);
  EXPECT_EQ(200, p->height);

  EXPECT_FALSE(SixelRasterSize("\x1bPq#0!12~\x1b\\").has_value());
}

TEST(TerminalCapsTest, FindSixelData_WithParameters) {
  const std::string image = "\x1bP0;1;0q\"1;1;12;12#0!12~\x1b\\";
  EXPECT_EQ(image, FindSixelData(image));
  const std::string no_params = "\x1bPq#0!12~\x1b\\";
  EXPECT_EQ(no_params, FindSixelData(no_params));
}

TEST(TerminalCapsTest, FindSixelData_RejectsOtherDCS) {
  // DECDLD (downloadable character set) and a DCS without a final byte.
  EXPECT_TRUE(FindSixelData("\x1bP1;1;1{0;0{~~~\x1b\\").empty());
  EXPECT_TRUE(FindSixelData("\x1bP1;2|17/abc\x1b\\").empty());
  EXPECT_TRUE(FindSixelData("\x1bP").empty());
}

TEST(TerminalCapsTest, FindSixelData_SkipsOtherDCSBeforeImage) {
  const std::string other = "\x1bP1;1;1{0;0{~~~\x1b\\";
  const std::string image = "\x1bPq\"1;1;12;12#0!12~\x1b\\";
  EXPECT_EQ(image, FindSixelData(other + image));
}

namespace {
// A caller that keeps sending a byte that isn't the end of a DSR reply,
// one every so often, without ever answering.
class DribblingIO final : public RemoteIO {
public:
  bool open() override { return true; }
  void close(bool) override {}
  unsigned char getW() override {
    const auto now = std::chrono::steady_clock::now();
    if (now < next_) {
      return 0;
    }
    next_ = now + std::chrono::milliseconds(100);
    return 'x';
  }
  bool disconnect() override { return true; }
  void purgeIn() override {}
  unsigned int put(unsigned char) override { return 1; }
  unsigned int read(char*, unsigned int) override { return 0; }
  unsigned int write(const char*, unsigned int count, bool) override { return count; }
  bool connected() override { return true; }
  bool incoming() override { return true; }
  [[nodiscard]] unsigned int GetHandle() const override { return 0; }

private:
  std::chrono::steady_clock::time_point next_{};
};
} // namespace

TEST(TerminalCapsTest, ProbeTerminal_DribblingCallerIsCapped) {
  DribblingIO io;
  const auto start = std::chrono::steady_clock::now();
  const auto r = ProbeTerminal(io, kDA1Query);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_FALSE(r.position.has_value());
  // Without the overall limit this would run until 512 bytes had arrived.
  EXPECT_LT(elapsed, std::chrono::milliseconds(4500));
}

TEST(TerminalCapsTest, FindSixelData_UnterminatedBeforeNextDCS) {
  const std::string image = "\x1bPq\"1;1;12;12#0!12~\x1b\\";
  // The first Sixel introducer has no ST of its own; don't span into the next.
  EXPECT_EQ(image, FindSixelData("\x1bPq#0!6~" + image));
  // Only an unterminated Sixel introducer.
  EXPECT_TRUE(FindSixelData("\x1bPq#0!6~").empty());
}
