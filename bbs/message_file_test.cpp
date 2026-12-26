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
#include "bbs/message_file.h"

#include "bbs/bbs_helper.h"
#include "core/file.h"
#include "sdk/msgapi/type2_text.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <filesystem>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk::msgapi;

class MessageFileTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    ASSERT_TRUE(helper.files().Mkdir("msgs"));
    a()->init_status_and_instances_for_test();
  }

  messagerec save(const std::string& text) {
    messagerec m{};
    m.storage_type = 2;
    EXPECT_TRUE(savefile(text, &m, kFileName));
    return m;
  }

  std::string read(const messagerec& m) {
    const auto text = readfile(&m, kFileName);
    return text.value_or("<<NONE>>");
  }

  std::filesystem::path path() const { return a()->config()->msgsdir() / "testsub.dat"; }

  // Saves text exactly as given, without the ^Z that savefile adds.
  messagerec save_raw(const std::string& text) {
    return Type2Text(path()).savefile(text).value_or(messagerec{});
  }

  // The contents of a block of the first section, up to its first null.
  std::string block(int num) {
    File f(path());
    if (!f.Open(File::modeReadOnly | File::modeBinary)) {
      return "<<NONE>>";
    }
    f.Seek(GAT_SECTION_SIZE + num * MSG_BLOCK_SIZE, File::Whence::begin);
    char b[MSG_BLOCK_SIZE + 1]{};
    f.Read(b, MSG_BLOCK_SIZE);
    return b;
  }

  static constexpr const char* kFileName = "testsub";
  BbsHelper helper;
};

TEST_F(MessageFileTest, SaveAndRead) {
  const auto m = save("Hello\r\n\x1a");
  EXPECT_EQ("Hello\r\n", read(m));
}

TEST_F(MessageFileTest, LineAdd_Short) {
  const auto m = save("Hello\r\n\x1a");
  lineadd(&m, "World", kFileName);
  EXPECT_EQ("Hello\r\nWorld\r\n", read(m));
}

TEST_F(MessageFileTest, LineAdd_Twice) {
  const auto m = save("Hello\r\n\x1a");
  lineadd(&m, "World", kFileName);
  lineadd(&m, "Again", kFileName);
  EXPECT_EQ("Hello\r\nWorld\r\nAgain\r\n", read(m));
}

TEST_F(MessageFileTest, LineAdd_SpillsIntoNextBlock) {
  const std::string text(500, 'a');
  const std::string line(100, 'b');
  const auto m = save(text + "\x1a");
  lineadd(&m, line, kFileName);
  EXPECT_EQ(text + line + "\r\n", read(m));
}

// The line used to be strcpy'd into a fixed size buffer, so a long enough
// line overflowed the heap. Now it's truncated to fit in two blocks.
TEST_F(MessageFileTest, LineAdd_VeryLongLineIsTruncated) {
  const auto m = save("Hello\r\n\x1a");
  lineadd(&m, std::string(5000, 'x'), kFileName);

  // Two blocks, less the existing text, "\r\n^Z" and a null terminator.
  constexpr auto expected_x = 2 * MSG_BLOCK_SIZE - 7 - 4;
  EXPECT_EQ("Hello\r\n" + std::string(expected_x, 'x') + "\r\n", read(m));
}

// The block chain comes from disk. Following an invalid chain used to read
// past the end of the GAT, or loop forever.
TEST_F(MessageFileTest, LineAdd_InvalidChainIsIgnored) {
  const auto m = save("Hello\r\n\x1a");
  auto bad = m;
  // A block that's not in use, so its GAT entry is 0.
  bad.stored_as = m.stored_as + 100;
  lineadd(&bad, "World", kFileName);
  EXPECT_EQ("Hello\r\n", read(m));
}

TEST_F(MessageFileTest, Read_OnlyControlZ) {
  const auto m = save("\x1a");
  EXPECT_EQ("", read(m));
}

// readfile removes the ^Z, so a message that's moved or copied is saved without
// one. WWIV 4.x needs it on disk to know where the text ends.
TEST_F(MessageFileTest, SaveAgain_KeepsControlZOnDisk) {
  const auto m1 = save("Hello\r\n\x1a");
  const auto m2 = save(read(m1));
  ASSERT_NE(+m1.stored_as, +m2.stored_as);
  EXPECT_EQ("Hello\r\n\x1a", block(m1.stored_as));
  EXPECT_EQ("Hello\r\n\x1a", block(m2.stored_as));
  EXPECT_EQ("Hello\r\n", read(m2));
}

TEST_F(MessageFileTest, Save_AddsControlZ) {
  const std::string full_block(MSG_BLOCK_SIZE, 'x');
  const auto m1 = save(full_block);
  EXPECT_EQ(full_block, block(m1.stored_as));
  EXPECT_EQ("\x1a", block(m1.stored_as + 1));
  EXPECT_EQ(full_block, read(m1));

  const auto m2 = save("");
  EXPECT_EQ("\x1a", block(m2.stored_as));
  EXPECT_EQ("", read(m2));
}

// Messages that older versions moved or copied have no ^Z to mark where a line
// goes.
TEST_F(MessageFileTest, LineAdd_NoControlZ) {
  const auto m = save_raw("Hello\r\n");
  lineadd(&m, "World", kFileName);
  EXPECT_EQ("Hello\r\nWorld\r\n", read(m));
  // The line fits in the first block, so the next message gets the second.
  EXPECT_EQ(m.stored_as + 1, save("Next\r\n\x1a").stored_as);
}

// The list of blocks used to be a fixed array of 128, which a message of more
// than 127 blocks overflowed.
TEST_F(MessageFileTest, SaveAndRead_MoreThan127Blocks) {
  const std::string text(200 * MSG_BLOCK_SIZE, 'x');
  const auto m = save(text + "\x1a");
  EXPECT_EQ(text, read(m));
}

// An area that fails to open for a reason other than being missing (here a directory
// with its name) must not be recreated, and reading or adding to it must not touch it.
TEST_F(MessageFileTest, OpenFailure_NotMissing_LeavesAreaAlone) {
  const auto path = a()->config()->msgsdir() / "testsub.dat";
  ASSERT_TRUE(std::filesystem::create_directories(path));
  messagerec m{};
  m.storage_type = 2;
  // In GAT section 1, so reading or adding would seek on the file if it went ahead.
  m.stored_as = GAT_NUMBER_ELEMENTS + 1;
  EXPECT_FALSE(readfile(&m, kFileName).has_value());
  lineadd(&m, "World", kFileName);
  EXPECT_TRUE(std::filesystem::is_directory(path));
}

TEST_F(MessageFileTest, SaveFile_InvalidStorageType_ReturnsFalse) {
  messagerec m{};
  m.storage_type = 3;
  m.stored_as = 1;
  EXPECT_FALSE(savefile("Hello\r\n\x1a", &m, kFileName));
  EXPECT_EQ(0xffffffffu, m.stored_as);
}

// A message that can't be saved must say so, and must not point at any blocks.
TEST_F(MessageFileTest, SaveFile_OpenFailure_ReturnsFalse) {
  const auto path = a()->config()->msgsdir() / "testsub.dat";
  ASSERT_TRUE(std::filesystem::create_directories(path));
  messagerec m{};
  m.storage_type = 2;
  m.stored_as = 1;
  EXPECT_FALSE(savefile("Hello\r\n\x1a", &m, kFileName));
  EXPECT_EQ(0xffffffffu, m.stored_as);
  EXPECT_TRUE(std::filesystem::is_directory(path));
}

// An empty file has no GAT to read, and used to get the one of the last area opened.
TEST_F(MessageFileTest, SaveFile_EmptyFile_DoesNotUseAnotherAreasGat) {
  messagerec other{};
  other.storage_type = 2;
  ASSERT_TRUE(savefile("Other\r\n\x1a", &other, "other"));
  {
    File f(path());
    ASSERT_TRUE(f.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite));
    ASSERT_EQ(0, f.length());
  }
  const auto m = save("Hello\r\n\x1a");
  EXPECT_EQ(1u, m.stored_as);
  EXPECT_EQ("Hello\r\n", read(m));
}

// The largest message, including the ^Z that savefile adds, fills a section.
TEST_F(MessageFileTest, SaveFile_LargestMessage) {
  const std::string text((GAT_NUMBER_ELEMENTS - 1) * MSG_BLOCK_SIZE - 1, 'x');
  EXPECT_EQ(text, read(save(text)));
}

// This used to add every section to the file, about 1 GB, looking for room.
TEST_F(MessageFileTest, SaveFile_TooLarge_ReturnsFalse) {
  save("Hello\r\n");
  const auto size = std::filesystem::file_size(path());
  messagerec m{};
  m.storage_type = 2;
  m.stored_as = 1;
  const std::string text((GAT_NUMBER_ELEMENTS - 1) * MSG_BLOCK_SIZE, 'x');
  EXPECT_FALSE(savefile(text, &m, kFileName));
  EXPECT_EQ(0xffffffffu, m.stored_as);
  EXPECT_EQ(size, std::filesystem::file_size(path()));
}
