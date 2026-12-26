// Tests for ReadLastLogLines(), used by the Recent choice when viewing net.log.
#include "bbs/menus/menusupp.h"

#include "core/test/file_helper.h"
#include <filesystem>
#include <string>
#include <vector>

#include "gtest/gtest.h"

using wwiv::bbs::menus::ReadLastLogLines;
using wwiv::core::test::FileHelper;

namespace {

// Builds "line 1\nline 2\n..." for count lines, using the given line ending.
std::string MakeLines(int count, const std::string& eol) {
  std::string s;
  for (auto i = 1; i <= count; i++) {
    s += "line " + std::to_string(i) + eol;
  }
  return s;
}

class ReadLastLogLinesTest : public ::testing::Test {
protected:
  std::filesystem::path Write(const std::string& name, const std::string& contents) {
    return helper_.CreateTempFile(name, contents);
  }

  FileHelper helper_;
};

TEST_F(ReadLastLogLinesTest, FewerThanTwentyFiveLines) {
  const auto path = Write("net.log", MakeLines(10, "\n"));
  const auto lines = ReadLastLogLines(path, 25);
  ASSERT_EQ(10u, lines.size());
  EXPECT_EQ("line 1", lines.front());
  EXPECT_EQ("line 10", lines.back());
}

TEST_F(ReadLastLogLinesTest, ExactlyTwentyFiveLines) {
  const auto path = Write("net.log", MakeLines(25, "\n"));
  const auto lines = ReadLastLogLines(path, 25);
  ASSERT_EQ(25u, lines.size());
  EXPECT_EQ("line 1", lines.front());
  EXPECT_EQ("line 25", lines.back());
}

TEST_F(ReadLastLogLinesTest, MoreThanTwentyFiveLines) {
  const auto path = Write("net.log", MakeLines(100, "\n"));
  const auto lines = ReadLastLogLines(path, 25);
  ASSERT_EQ(25u, lines.size());
  for (auto i = 0; i < 25; i++) {
    EXPECT_EQ("line " + std::to_string(76 + i), lines.at(i));
  }
}

TEST_F(ReadLastLogLinesTest, MoreThanTwentyFiveLines_CRLF) {
  const auto path = Write("net.log", MakeLines(40, "\r\n"));
  const auto lines = ReadLastLogLines(path, 25);
  ASSERT_EQ(25u, lines.size());
  EXPECT_EQ("line 16", lines.front());
  EXPECT_EQ("line 40", lines.back());
  for (const auto& line : lines) {
    EXPECT_EQ(std::string::npos, line.find('\r'));
  }
}

TEST_F(ReadLastLogLinesTest, NoTrailingNewline) {
  const auto path = Write("net.log", "line 1\nline 2\nline 3");
  const auto lines = ReadLastLogLines(path, 25);
  ASSERT_EQ(3u, lines.size());
  EXPECT_EQ("line 3", lines.back());
}

TEST_F(ReadLastLogLinesTest, EmptyFile) {
  const auto path = Write("net.log", "");
  EXPECT_TRUE(ReadLastLogLines(path, 25).empty());
}

TEST_F(ReadLastLogLinesTest, MissingFile) {
  const auto path = helper_.CreateTempFilePath("does-not-exist.log");
  ASSERT_FALSE(std::filesystem::exists(path));
  EXPECT_TRUE(ReadLastLogLines(path, 25).empty());
}

} // namespace
