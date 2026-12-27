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
#include "bbs/srrcv.h"

#include "bbs/bbs.h"
#include "bbs/bbs_helper.h"
#include "bbs/zmodem_sender.h"
#include "core/file.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <string>

using namespace wwiv::core;

class ZmodemReceiveTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    ASSERT_TRUE(helper.files().Mkdir("temp"));
    ASSERT_TRUE(helper.files().Mkdir("dest"));
    helper.sess().dirs().temp_directory(helper.files().DirName("temp"));
    want = FilePath(helper.files().DirName("dest"), "up.txt");
    sender = new ZmodemSender();
    // This owns it.
    a()->SetCommForTest(sender);
  }

  bool Receive() {
    sender->Finish();
    return zmodem_receive(want);
  }
  std::string received() { return helper.files().ReadFile(want); }
  bool temp_is_empty() {
    return std::filesystem::is_empty(helper.sess().dirs().temp_directory());
  }

  BbsHelper helper{};
  std::filesystem::path want;
  ZmodemSender* sender{nullptr};
};

TEST_F(ZmodemReceiveTest, SameName) {
  sender->AddFile("UP.TXT", "data");
  EXPECT_TRUE(Receive());
  EXPECT_EQ("data", received());
  EXPECT_TRUE(temp_is_empty());
}

TEST_F(ZmodemReceiveTest, OtherName) {
  sender->AddFile("My File.txt", "data");
  EXPECT_TRUE(Receive());
  EXPECT_EQ("data", received());
  EXPECT_TRUE(temp_is_empty());
}

TEST_F(ZmodemReceiveTest, SeveralFiles) {
  sender->AddFile("one.txt", "one");
  sender->AddFile("up.txt", "data");
  EXPECT_TRUE(Receive());
  EXPECT_EQ("data", received());
}

TEST_F(ZmodemReceiveTest, SeveralFiles_OtherNames) {
  sender->AddFile("one.txt", "one");
  sender->AddFile("two.txt", "two");
  EXPECT_FALSE(Receive());
  EXPECT_FALSE(File::Exists(want));
}

TEST_F(ZmodemReceiveTest, NoFile) {
  EXPECT_FALSE(Receive());
  EXPECT_FALSE(File::Exists(want));
}

// The sender can't choose the directory.
TEST_F(ZmodemReceiveTest, NameWithPath) {
  const auto outside = FilePath(helper.files().TempDir(), "outside.txt");
  for (const auto& name : {std::string("../outside.txt"), outside.string(),
                           std::string("..\\outside.txt")}) {
    sender->AddFile(name, "data");
    EXPECT_TRUE(Receive()) << name;
    EXPECT_FALSE(File::Exists(outside)) << name;
    EXPECT_EQ("data", received()) << name;
    EXPECT_TRUE(temp_is_empty()) << name;
    EXPECT_TRUE(File::Remove(want));
  }
}
