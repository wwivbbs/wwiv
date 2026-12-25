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
#include "bbs/attach.h"

#include "bbs/bbs.h"
#include "bbs/email_fixture.h"
#include "core/file.h"
#include "core/strings.h"
#include "sdk/config.h"

#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

// These pin down what attach_file does today, so it can move to sdk/msgapi without changing it.
class AttachFileTest : public EmailFixture {
protected:
  std::string Attach(const std::string& keys, int mode = 0) {
    return Run(keys, [&] { attach_file(mode); });
  }

  // Mail that the online user sent to user 2.
  static mailrec SentMail(const std::string& title, uint8_t status = 0) {
    auto m = NewMail(title, 2, 1, 0);
    m.status = status;
    AddRecord(m);
    return m;
  }
};

TEST_F(AttachFileTest, NothingSent) {
  AddMail("from user 2", 2);
  EXPECT_FALSE(Attach("").contains("Subj"));
}

// Starts with the newest, and leaves out mail that others sent.
TEST_F(AttachFileTest, ListsSentMail) {
  SentMail("first");
  AddMail("from user 2", 2);
  SentMail("second");
  const auto out = Attach("NN");
  const auto first = out.find("first");
  const auto second = out.find("second");
  ASSERT_NE(std::string::npos, first) << out;
  ASSERT_NE(std::string::npos, second) << out;
  EXPECT_LT(second, first);
  EXPECT_FALSE(out.contains("from user 2"));
  EXPECT_TRUE(out.contains("User2 #2"));
}

TEST_F(AttachFileTest, Quit) {
  SentMail("first");
  SentMail("second");
  EXPECT_FALSE(Attach("Q").contains("first"));
}

TEST_F(AttachFileTest, Read) {
  const auto m = SentMail("hello", status_file);
  AddAttachment(m, "file.txt");
  const auto out = Attach("RQ");
  EXPECT_TRUE(out.contains("Text of hello"));
  EXPECT_TRUE(out.contains("file.txt (4 bytes)")) << out;
  EXPECT_EQ(status_file, mail()[0].status);
}

TEST_F(AttachFileTest, Read_AttachmentMissing) {
  SentMail("hello", status_file);
  EXPECT_TRUE(Attach("Q").contains("Unknown or missing"));
}

TEST_F(AttachFileTest, DeleteAttachment) {
  const auto other = SentMail("other", status_file);
  AddAttachment(other, "other.txt");
  const auto m = SentMail("hello", status_file);
  AddAttachment(m, "file.txt");
  EXPECT_TRUE(Attach("ADQ").contains("File attachment removed"));
  const auto records = mail();
  EXPECT_EQ(status_file, records[0].status);
  EXPECT_EQ(0, records[1].status);
  EXPECT_TRUE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "other.txt")));
  EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "file.txt")));
  const auto fsr = attachments();
  ASSERT_EQ(2u, fsr.size());
  EXPECT_EQ(static_cast<int32_t>(other.daten), fsr[0].id);
  EXPECT_EQ(0, fsr[1].id);
}

TEST_F(AttachFileTest, KeepAttachment) {
  const auto m = SentMail("hello", status_file);
  AddAttachment(m, "file.txt");
  Attach("AQQ");
  EXPECT_EQ(status_file, mail()[0].status);
  EXPECT_TRUE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "file.txt")));
}

// The user and system numbers are shown the wrong way around.
TEST_F(AttachFileTest, ListsNetworkMail) {
  auto m = NewMail("hello", 3, 1, 0);
  m.tosys = 2;
  AddRecord(m);
  EXPECT_TRUE(Attach("Q").contains("User 2 System 3"));
}

// The result of the copy is checked the wrong way around, so a sysop can't attach a file from
// disk: the file is copied but not attached. WWIV 4.30 attached it.
TEST_F(AttachFileTest, SysopAttach_FromDisk_Fails) {
  MakeSysop();
  helper.files().CreateTempFile("UP.TXT", "data");
  SentMail("hello");
  // The Return is for the key that it waits for after the error.
  EXPECT_TRUE(Attach("AUP.TXT\rY\rQ").contains("Error in copy"));
  EXPECT_EQ(0, mail()[0].status);
  EXPECT_TRUE(attachments().empty());
  EXPECT_TRUE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "up.txt")));
}
