/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2016-2022, WWIV Software Services             */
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

#include "core/file.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "sdk/msgapi/message_api_wwiv.h"
#include "sdk/msgapi/type2_text.h"
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace std;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::strings;

class Type2TextTest : public testing::Test {
public:
  void SetUp() override {
    path_ = helper.CreateTempFilePath("foo.dat");
    t_ = std::make_unique<Type2Text>(path_);
  }

  [[nodiscard]] bool CreateMsgTextFile() const {
    File f(path_);
    if (!f.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite)) {
      return false;
    }
    f.set_length(GAT_SECTION_SIZE + (75L * 1024L));

    return true;
  }

  [[nodiscard]] std::optional<messagerec> save_message(const std::string& text) {
    return t_->savefile(text);
  }

  [[nodiscard]] std::optional<std::string> readfile(const messagerec& m) const {
    return t_->readfile(m);
  }

  wwiv::core::test::FileHelper helper;
  unique_ptr<Type2Text> t_;
  std::filesystem::path path_;
};

TEST_F(Type2TextTest, Empty) {
  ASSERT_TRUE(CreateMsgTextFile());

  File f(path_);
  ASSERT_TRUE(f.Open(File::modeBinary | File::modeReadWrite));
  auto gat = t_->load_gat(f, 0);
  for (const auto g : gat) {
    EXPECT_EQ(g, 0);
  }
}

TEST_F(Type2TextTest, NotEmpty) {
  ASSERT_TRUE(CreateMsgTextFile());

  auto m = t_->savefile("Hello World");
  ASSERT_TRUE(m.has_value());
  EXPECT_EQ(+m->stored_as, 1u);
}

TEST_F(Type2TextTest, Save_Then_Load) {
  ASSERT_TRUE(CreateMsgTextFile());

  auto m1 = save_message("Hello World");
  ASSERT_EQ(1u, +m1->stored_as);
  auto m2 = save_message("Hello World2");
  ASSERT_EQ(2u, +m2->stored_as);

  auto out = readfile(m1.value());
  ASSERT_EQ("Hello World", *out);

  out = readfile(m2.value());
  ASSERT_EQ("Hello World2", *out);
}

TEST_F(Type2TextTest, TwoBlocks) {
  ASSERT_TRUE(CreateMsgTextFile());

  auto m1 = save_message("Hello World");
  ASSERT_EQ(1u, +m1->stored_as);

  const std::string two_blocks(513, 'x');
  auto m2 = save_message(two_blocks);
  ASSERT_EQ(2u, +m2->stored_as);

  auto m4 = save_message("Hello World");
  ASSERT_EQ(4u, +m4->stored_as);

  auto out = readfile(m2.value());
  ASSERT_EQ(two_blocks, *out);
}

TEST_F(Type2TextTest, Reuse_Block_After_Delete) {
  ASSERT_TRUE(CreateMsgTextFile());

  auto m1 = save_message("Hello World");
  ASSERT_EQ(1u, +m1->stored_as);
  auto m2 = save_message("Hello World2");
  ASSERT_EQ(2u, +m2->stored_as);

  ASSERT_TRUE(t_->remove_link(m1.value()));
  auto m3 = save_message("Hello World3");
  ASSERT_EQ(1u, +m3->stored_as);

}

TEST_F(Type2TextTest, Move_To_Next_Gat_Section) {
  ASSERT_TRUE(CreateMsgTextFile());

  // 64 blocks with the ^Z that savefile adds.
  const std::string msg32k(32 * 1024 - 1, 'x');
  // Fill up first section.  First section will have only 63 free blocks
  for (auto i = 0; i < 31; i++) {
    auto m = save_message(msg32k);
    ASSERT_EQ(static_cast<uint32_t>(i * 64) + 1, +m->stored_as);
  }

  // Need 64 blocks, so will start in 2nd section.
  auto m2 = save_message(msg32k);
  ASSERT_EQ(1u, +m2->stored_as / 2048);
  ASSERT_EQ(1u, +m2->stored_as % 2048);

  // Need 1 blocks, so will start in 1nd section again.
  auto m3 = save_message("Hello World3");
  ASSERT_EQ(0u, +m3->stored_as / 2048);
  ASSERT_EQ(1985u, +m3->stored_as % 2048);
}

TEST_F(Type2TextTest, Read_StripsControlZ) {
  ASSERT_TRUE(CreateMsgTextFile());

  const std::string two_blocks(600, 'x');
  for (const auto& text : {std::string(), std::string("Hello\r\n"), two_blocks}) {
    const auto m = save_message(text + "\x1a");
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(text, readfile(*m).value_or("<<NONE>>"));
  }
}

// A message's blocks, including the ^Z that savefile adds, must all be in one section, and block 0
// isn't used.
TEST_F(Type2TextTest, Save_LargestMessage) {
  ASSERT_TRUE(CreateMsgTextFile());

  const std::string largest((GAT_NUMBER_ELEMENTS - 1) * MSG_BLOCK_SIZE - 1, 'x');
  const auto m = save_message(largest);
  ASSERT_TRUE(m.has_value());
  EXPECT_EQ(largest, readfile(*m).value_or("<<NONE>>"));
}

TEST_F(Type2TextTest, Save_TooLarge) {
  ASSERT_TRUE(CreateMsgTextFile());

  const auto size = std::filesystem::file_size(path_);
  const std::string too_large((GAT_NUMBER_ELEMENTS - 1) * MSG_BLOCK_SIZE, 'x');
  EXPECT_FALSE(save_message(too_large).has_value());
  // It didn't add sections looking for one with room.
  EXPECT_EQ(size, std::filesystem::file_size(path_));
}

TEST_F(Type2TextTest, Save_AllSectionsFull) {
#ifdef _WIN32
  GTEST_SKIP() << "Needs a 1 GB file, which is only sparse on other platforms.";
#endif
  {
    File f(path_);
    ASSERT_TRUE(f.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite));
    const std::vector<gati_t> full(GAT_NUMBER_ELEMENTS, 0xffff);
    for (auto section = 0; section < 1024; section++) {
      t_->save_gat(f, section, full);
    }
  }
  EXPECT_FALSE(save_message("Hello World").has_value());
}

// Mail and posts whose text couldn't be saved used to be left with a stored_as of 0xffffffff.
// Looking for that text made the file 2 TB long.
TEST_F(Type2TextTest, TextPastTheEnd_LeavesFileAlone) {
  ASSERT_TRUE(save_message("Hello World").has_value());
  const auto size = std::filesystem::file_size(path_);
  messagerec m{};
  m.storage_type = STORAGE_TYPE;
  for (const uint32_t stored_as : {0xffffffffu, GAT_NUMBER_ELEMENTS + 1u}) {
    m.stored_as = stored_as;
    EXPECT_EQ("", readfile(m).value_or("<<NONE>>"));
    EXPECT_FALSE(t_->remove_link(m));
    EXPECT_EQ(size, std::filesystem::file_size(path_));
  }
}

TEST_F(Type2TextTest, OtherStorageTypes_LeaveFileAlone) {
  const auto m = save_message("Hello World");
  ASSERT_TRUE(m.has_value());
  auto old = *m;
  old.storage_type = 1;
  EXPECT_FALSE(readfile(old).has_value());
  EXPECT_FALSE(t_->remove_link(old));
  EXPECT_EQ("Hello World", readfile(*m).value_or("<<NONE>>"));
}
