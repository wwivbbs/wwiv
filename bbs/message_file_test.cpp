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
#include "core/datafile.h"
#include "core/file.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/type2_text.h"
#include "sdk/status.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <filesystem>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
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

// The list of blocks used to be a fixed array of 128, which a message of more
// than 127 blocks overflowed.
TEST_F(MessageFileTest, SaveAndRead_MoreThan127Blocks) {
  const std::string text(200 * MSG_BLOCK_SIZE, 'x');
  const auto m = save(text + "\x1a");
  EXPECT_EQ(text, read(m));
}

// An area that fails to open for a reason other than being missing (here a directory
// with its name) must not be recreated, and reading it must not touch it.
TEST_F(MessageFileTest, OpenFailure_NotMissing_LeavesAreaAlone) {
  const auto path = a()->config()->msgsdir() / "testsub.dat";
  ASSERT_TRUE(std::filesystem::create_directories(path));
  messagerec m{};
  m.storage_type = 2;
  // In GAT section 1, so reading would seek on the file if it went ahead.
  m.stored_as = GAT_NUMBER_ELEMENTS + 1;
  EXPECT_FALSE(readfile(&m, kFileName).has_value());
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

TEST_F(MessageFileTest, RemoveLink_FreesTheBlocks) {
  const auto m1 = save(std::string(2 * MSG_BLOCK_SIZE, 'x'));
  const auto m2 = save("Second");
  remove_link(&m1, kFileName);
  EXPECT_EQ("Second", read(m2));
  EXPECT_EQ(+m1.stored_as, +save("Third").stored_as);
}

TEST_F(MessageFileTest, SecondSection) {
  const auto m1 = save(std::string((GAT_NUMBER_ELEMENTS - 1) * MSG_BLOCK_SIZE - 1, 'x'));
  const auto m2 = save("Second section");
  EXPECT_EQ(GAT_NUMBER_ELEMENTS + 1u, m2.stored_as);
  EXPECT_EQ("Second section", read(m2));
  remove_link(&m1, kFileName);
  EXPECT_EQ("Second section", read(m2));
  EXPECT_EQ(1u, save("First section").stored_as);
}

// Block 0 isn't used, so there's no text to read.
TEST_F(MessageFileTest, ReadFile_NoText) {
  save("Hello");
  messagerec m{};
  m.storage_type = 2;
  helper.io()->Clear();
  EXPECT_FALSE(readfile(&m, kFileName).has_value());
  EXPECT_NE(std::string::npos, helper.io()->captured().find("No message found."));
}

// Only text that isn't there is reported to the user, not text that can't be read.
TEST_F(MessageFileTest, ReadFile_OtherStorageType_NoOutput) {
  save("Hello");
  messagerec m{};
  m.storage_type = 1;
  helper.io()->Clear();
  EXPECT_FALSE(readfile(&m, kFileName).has_value());
  EXPECT_EQ("", helper.io()->captured());
}

TEST_F(MessageFileTest, ReadFile_OpenFailure_NoOutput) {
  ASSERT_TRUE(std::filesystem::create_directories(path()));
  messagerec m{};
  m.storage_type = 2;
  helper.io()->Clear();
  EXPECT_FALSE(readfile(&m, kFileName).has_value());
  EXPECT_EQ("", helper.io()->captured());
}

TEST_F(MessageFileTest, OtherStorageTypes_LeaveFileAlone) {
  const auto m = save("Hello");
  auto old = m;
  old.storage_type = 1;
  EXPECT_FALSE(readfile(&old, kFileName).has_value());
  remove_link(&old, kFileName);
  EXPECT_TRUE(savefile("Other", &old, kFileName));
  EXPECT_EQ(+m.stored_as, +old.stored_as);
  EXPECT_EQ("Hello", read(m));
}

// Other nodes look at this to see that the posts changed.
TEST_F(MessageFileTest, ChangesAreCounted) {
  {
    DataFile<statusrec_t> f(FilePath(a()->config()->datadir(), STATUS_DAT),
                            File::modeBinary | File::modeCreateFile | File::modeReadWrite);
    const statusrec_t status{};
    ASSERT_TRUE(f && f.Write(0, &status));
  }
  const auto count = [] {
    return a()->status_manager()->get_status()->filechanged(Status::file_change_posts);
  };
  const auto start = count();
  const auto m = save("Hello");
  EXPECT_EQ(start + 1, count());
  (void)read(m);
  EXPECT_EQ(start + 1, count());
  remove_link(&m, kFileName);
  EXPECT_EQ(start + 2, count());
}
