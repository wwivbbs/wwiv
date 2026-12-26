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
#include "bbs/email.h"
#include "bbs/email_fixture.h"
#include "bbs/zmodem_sender.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/protocols.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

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

  static void ExpectAttached(const mailrec& m, const std::string& filename, uint32_t size = 4) {
    const auto records = attachments();
    const auto it = std::find_if(records.begin(), records.end(), [&](const filestatusrec& r) {
      return r.id == static_cast<int32_t>(m.daten);
    });
    ASSERT_NE(records.end(), it);
    EXPECT_EQ(filename, it->filename);
    EXPECT_EQ(size, it->numbytes);
    const auto path = FilePath(a()->GetAttachmentDirectory(), filename);
    ASSERT_TRUE(File::Exists(path));
    EXPECT_EQ(size, std::filesystem::file_size(path));
  }

  // For tests with one mail.
  static void ExpectNotAttached(const std::string& filename) {
    EXPECT_EQ(0, mail()[0].status);
    EXPECT_TRUE(attachments().empty());
    EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), filename)));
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

// Another node deletes the mail while the user is at the prompt, and new mail gets its place.
TEST_F(AttachFileTest, Read_OtherMailNow) {
  const auto m = SentMail("hello");
  BeforeKey('R', [&] {
    ASSERT_TRUE(OpenEmailApi()->DeleteMessage(0));
    const auto secret = NewMail("secret", 3, 2, 0);
    ASSERT_EQ(m.msg.stored_as, secret.msg.stored_as);
    AddRecord(secret);
  });
  const auto out = Attach("RQ");
  EXPECT_FALSE(out.contains("Text of")) << out;
  EXPECT_TRUE(out.contains("has been deleted")) << out;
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

TEST_F(AttachFileTest, ListsNetworkMail) {
  auto m = NewMail("hello", 3, 1, 0);
  m.tosys = 2;
  AddRecord(m);
  EXPECT_TRUE(Attach("Q").contains("User 3 System 2"));
}

TEST_F(AttachFileTest, SysopAttach_FromDisk) {
  MakeSysop();
  helper.files().CreateTempFile("UP.TXT", "data");
  SentMail("other");
  const auto m = SentMail("hello");
  EXPECT_TRUE(Attach("AUP.TXT\rYYQ").contains("File attached"));
  const auto records = mail();
  EXPECT_EQ(0, records[0].status);
  EXPECT_EQ(status_file, records[1].status);
  ExpectAttached(m, "up.txt");
}

TEST_F(AttachFileTest, SysopAttach_KeepsCaseOfPath) {
  MakeSysop();
  helper.files().Mkdir("MixedDir");
  helper.files().CreateTempFile("MixedDir/lower.txt", "data");
  const auto m = SentMail("hello");
  Attach("AMixedDir/lower.txt\rYYQ");
  ExpectAttached(m, "lower.txt");
}

TEST_F(AttachFileTest, SysopAttach_Wildcard_OneFile) {
  MakeSysop();
  helper.files().Mkdir("files");
  helper.files().CreateTempFile("files/one.txt", "data");
  const auto m = SentMail("hello");
  EXPECT_TRUE(Attach("Afiles/*.txt\rYYYQ").contains("One file found: one.txt"));
  ExpectAttached(m, "one.txt");
}

TEST_F(AttachFileTest, SysopAttach_Wildcard_ManyFiles) {
  MakeSysop();
  helper.files().Mkdir("files");
  for (const auto* name : {"f1.txt", "f2.txt", "f3.txt", "f4.txt", "f5.txt", "f6.txt"}) {
    helper.files().CreateTempFile(StrCat("files/", name), name);
  }
  const auto m = SentMail("hello");
  const auto out = Attach("Afiles/*.txt\rF2.TXT\rYYQ");
  EXPECT_TRUE(out.contains("f1.txt")) << out;
  EXPECT_TRUE(out.contains("f6.txt")) << out;
  ExpectAttached(m, "f2.txt", 6);
}

TEST_F(AttachFileTest, SysopAttach_Wildcard_NothingPicked) {
  MakeSysop();
  helper.files().Mkdir("files");
  SentMail("hello");
  EXPECT_TRUE(Attach("Afiles/*.txt\rQ").contains("No files found"));
  helper.files().CreateTempFile("files/one.txt", "data");
  helper.files().CreateTempFile("files/two.txt", "data");
  Attach("Afiles/*.txt\r\rQ");
  ExpectNotAttached("one.txt");
}

// The clock can be set back after mail was sent.
TEST_F(AttachFileTest, SentInTheFuture) {
  auto m = NewMail("hello", 2, 1, 0);
  m.daten = daten_t_now() + 3600;
  AddRecord(m);
  EXPECT_TRUE(Attach("Q").contains(" 0 days ago"));
}

TEST_F(AttachFileTest, SysopAttach_NoSuchFile) {
  MakeSysop();
  SentMail("hello");
  EXPECT_TRUE(Attach("AUP.TXT\rQ").contains("doesn't exist"));
  ExpectNotAttached("up.txt");
}

// The name wouldn't fit in attach.dat.
TEST_F(AttachFileTest, SysopAttach_LongName) {
  MakeSysop();
  helper.files().CreateTempFile("LONGNAME1.TXT", "data");
  SentMail("hello");
  EXPECT_TRUE(Attach("ALONGNAME1.TXT\rQ").contains("invalid filename"));
  ExpectNotAttached("longname1.txt");
}

TEST_F(AttachFileTest, SysopAttach_ChangesMind) {
  MakeSysop();
  helper.files().CreateTempFile("UP.TXT", "data");
  SentMail("hello");
  Attach("AUP.TXT\rYNQ");
  ExpectNotAttached("up.txt");
}

TEST_F(AttachFileTest, SysopAttach_NewName) {
  MakeSysop();
  helper.files().CreateTempFile("UP.TXT", "new data");
  const auto other = SentMail("other", status_file);
  AddAttachment(other, "up.txt");
  const auto m = SentMail("hello");
  // UP.TXT is taken, so it asks again.
  const auto out = Attach("AUP.TXT\rYYUP.TXT\rYUP2.TXT\rYQ");
  EXPECT_TRUE(out.contains("Target file exists")) << out;
  EXPECT_TRUE(out.contains("Try Again")) << out;
  ExpectAttached(other, "up.txt", 4);
  ExpectAttached(m, "up2.txt", 8);
}

TEST_F(AttachFileTest, SysopAttach_Overwrite) {
  MakeSysop();
  helper.files().CreateTempFile("NEW.TXT", "new data");
  const auto m = SentMail("hello", status_file);
  AddAttachment(m, "old.txt");
  Attach("AONEW.TXT\rYYQ");
  EXPECT_EQ(status_file, mail()[0].status);
  ExpectAttached(m, "new.txt", 8);
  EXPECT_EQ(1u, attachments().size());
  EXPECT_FALSE(File::Exists(FilePath(a()->GetAttachmentDirectory(), "old.txt")));
}

// The built-in Zmodem saves the file with the caller's name for it, up.txt, which is taken here.
TEST_F(AttachFileTest, UploadZmodem_NewName) {
  const auto other = SentMail("other", status_file);
  AddAttachment(other, "up.txt");
  const auto m = SentMail("hello");
  auto* sender = new ZmodemSender();
  sender->AddFile("up.txt", "new data");
  sender->Finish();
  // This owns it.
  a()->SetCommForTest(sender);
  a()->sess().incom(true);
  const auto out = Attach("AUP.TXT\rYUP2.TXT\rZYQ");
  EXPECT_TRUE(out.contains("File attached")) << out;
  ExpectAttached(other, "up.txt");
  ExpectAttached(m, "up2.txt", 8);
}

#ifndef _WIN32

// The caller uploads with an external protocol, which is a command that writes the file.
class AttachUploadTest : public AttachFileTest {
protected:
  void SetUp() override {
    AttachFileTest::SetUp();
    // Running a program changes the current directory to the BBS's, which is deleted.
    cwd_ = std::filesystem::current_path();
    a()->set_spawn_option_for_test(SPAWNOPT_PROT_SINGLE, EFLAG_NOHUP);
    a()->protocols = std::make_unique<Protocols>();
    protocol_t p{};
    p.number = Protocols::kFirstExternal;
    p.description = "Test";
    p.receive_command = "printf data > %3";
    a()->protocols->protocols().push_back(p);
    a()->sess().incom(true);
  }
  void TearDown() override {
    std::filesystem::current_path(cwd_);
    AttachFileTest::TearDown();
  }

  std::filesystem::path cwd_;
};

TEST_F(AttachUploadTest, Upload) {
  const auto m = SentMail("hello");
  const auto out = Attach("AUP.TXT\rTYQ");
  EXPECT_TRUE(out.contains("File attached")) << out;
  EXPECT_FALSE(out.contains("Batch")) << out;
  EXPECT_EQ(status_file, mail()[0].status);
  ExpectAttached(m, "up.txt");
}

TEST_F(AttachUploadTest, Upload_NewName) {
  const auto other = SentMail("other", status_file);
  AddAttachment(other, "up.txt");
  const auto m = SentMail("hello");
  Attach("AUP.TXT\rYUP2.TXT\rTYQ");
  ExpectAttached(other, "up.txt");
  ExpectAttached(m, "up2.txt");
}

TEST_F(AttachUploadTest, Upload_Aborted) {
  SentMail("hello");
  Attach("AUP.TXT\rQQ");
  ExpectNotAttached("up.txt");
}

// These are devices on Windows.
TEST_F(AttachUploadTest, Upload_DeviceName) {
  SentMail("hello");
  EXPECT_TRUE(Attach("ACOM1\rQ").contains("invalid filename"));
  ExpectNotAttached("com1");
  EXPECT_TRUE(Attach("APRN.TXT\rQ").contains("invalid filename"));
  ExpectNotAttached("prn.txt");
}

TEST_F(AttachUploadTest, Upload_InvalidName) {
  SentMail("hello");
  EXPECT_TRUE(Attach("A*.TXT\rQ").contains("invalid filename"));
  ExpectNotAttached("*.txt");
}

#endif
