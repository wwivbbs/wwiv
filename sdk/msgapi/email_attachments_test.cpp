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

#include "core/file.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/email_attachments.h"
#include "sdk/sdk_helper.h"

#include <filesystem>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;

class EmailAttachmentsTest : public testing::Test {
protected:
  [[nodiscard]] std::string name(daten_t daten) const {
    const auto fsr = attachments.find(daten);
    return fsr ? fsr->filename : "";
  }
  [[nodiscard]] std::uintmax_t num_records() const {
    return std::filesystem::file_size(FilePath(helper.datadir(), ATTACH_DAT)) /
           sizeof(filestatusrec);
  }

  SdkHelper helper;
  EmailAttachments attachments{helper.datadir()};
};

TEST_F(EmailAttachmentsTest, NoFile) {
  EXPECT_FALSE(attachments.find(100));
  EXPECT_FALSE(attachments.Remove(100));
  EXPECT_FALSE(File::Exists(FilePath(helper.datadir(), ATTACH_DAT)));
}

TEST_F(EmailAttachmentsTest, Add) {
  ASSERT_TRUE(attachments.Add(100, "one.txt", 10));
  // The longest name that fits.
  ASSERT_TRUE(attachments.Add(200, "filename.txt", 20));
  EXPECT_EQ("one.txt", name(100));
  EXPECT_EQ("filename.txt", name(200));
  EXPECT_EQ(20u, attachments.find(200)->numbytes);
  EXPECT_FALSE(attachments.find(300));
}

// A shortened name wouldn't be the name of the file.
TEST_F(EmailAttachmentsTest, Add_InvalidName) {
  EXPECT_FALSE(attachments.Add(100, "filename1.txt", 10));
  EXPECT_FALSE(attachments.Add(100, "", 10));
  EXPECT_FALSE(attachments.find(100));
}

TEST_F(EmailAttachmentsTest, Remove) {
  ASSERT_TRUE(attachments.Add(100, "one.txt", 10));
  ASSERT_TRUE(attachments.Add(200, "two.txt", 20));
  const auto removed = attachments.Remove(100);
  ASSERT_TRUE(removed);
  EXPECT_STREQ("one.txt", removed->filename);
  EXPECT_FALSE(attachments.find(100));
  EXPECT_FALSE(attachments.Remove(100));
  EXPECT_EQ("two.txt", name(200));

  // The next one uses its record.
  ASSERT_TRUE(attachments.Add(300, "three.txt", 30));
  EXPECT_EQ(2u, num_records());
  EXPECT_EQ("three.txt", name(300));
}

// 0 marks the records of removed files, so it can't be used to find one.
TEST_F(EmailAttachmentsTest, ZeroTimeStamp) {
  ASSERT_TRUE(attachments.Add(100, "one.txt", 10));
  ASSERT_TRUE(attachments.Remove(100));
  EXPECT_FALSE(attachments.find(0));
  EXPECT_FALSE(attachments.Remove(0));
  EXPECT_FALSE(attachments.Add(0, "zero.txt", 10));
}
