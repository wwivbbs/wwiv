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

#include <memory>
#include <string>
#include <vector>

#include "core/file.h"
#include <filesystem>
#include "core/strings.h"
#include "sdk/config.h"
#include "core/datetime.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/msgapi/msgapi.h"
#include "sdk/msgapi/message_api_wwiv.h"
#include "sdk/sdk_helper.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

using namespace std;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::strings;

class EmailTest: public testing::Test {
public:
  void SetUp() override {
    MessageApiOptions options{};
    options.overflow_strategy = OverflowStrategy::delete_none;
    auto* a = new WWIVMessageApi(options, helper.config(), {}, new NullLastReadImpl());
    email = a->OpenEmail();
    api.reset(a);
  }

  [[nodiscard]] bool Add(uint16_t from, uint16_t to, const std::string& title, const std::string& text) const {
    EmailData e{};
    e.title = title;
    e.text = text;
    e.daten = daten_t_now();
    e.from_user = from;
    e.user_number = to;
    return email->AddMessage(e);
  }

  SdkHelper helper;
  unique_ptr<WWIVMessageApi> api;
  unique_ptr<WWIVEmail> email;
};

TEST_F(EmailTest, BasicCase) {
  // new area.
  EXPECT_EQ(0, email->number_of_messages());

  EXPECT_TRUE(File::Exists(FilePath(helper.datadir(), EMAIL_DAT)));
  EXPECT_TRUE(File::Exists(FilePath(helper.msgsdir(), EMAIL_DAT)));
}

TEST_F(EmailTest, Create) {
  // new area.
  EXPECT_EQ(0, email->number_of_messages());

  // Add a new message, expect it to be there.
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  EXPECT_EQ(1, email->number_of_messages()) << FilePath(helper.datadir(), EMAIL_DAT);

  // Read it back and make sure.
  mailrec nm{};
  ASSERT_TRUE(email->read_email_header(0, nm));
  EXPECT_STREQ("Title", nm.title);
}

TEST_F(EmailTest, Delete) {
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  ASSERT_TRUE(Add(1, 2, "Title2", "Text2"));
  ASSERT_TRUE(Add(1, 3, "Title3", "Text3"));
  EXPECT_EQ(3, email->number_of_messages()) << FilePath(helper.datadir(), EMAIL_DAT);

  email->DeleteAllMailToOrFrom(2);
  EXPECT_EQ(1, email->number_of_messages()) << FilePath(helper.datadir(), EMAIL_DAT);
  mailrec nm{};
  EXPECT_FALSE(email->read_email_header(0, nm));
  EXPECT_FALSE(email->read_email_header(1, nm));
  EXPECT_TRUE(email->read_email_header(2, nm));
}

// Carbon copies share the text, without status_multimail to say so. Deleting one of them
// used to free the text of the others.
TEST_F(EmailTest, Delete_SharedText_FreedWithTheLastMail) {
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  mailrec copy{};
  ASSERT_TRUE(email->read_email_header(0, copy));
  const auto msg = copy.msg;
  copy.touser = 3;
  email.reset();
  {
    DataFile<mailrec> file(FilePath(helper.datadir(), EMAIL_DAT),
                           File::modeBinary | File::modeReadWrite);
    ASSERT_TRUE(file);
    ASSERT_TRUE(file.Write(1, &copy));
  }
  email = api->OpenEmail();

  // A freed block can still be read until it's used again, so check what the next mail uses.
  ASSERT_TRUE(email->DeleteMessage(0));
  ASSERT_TRUE(Add(1, 4, "Next", "Next"));
  mailrec m{};
  std::string text;
  ASSERT_TRUE(email->read_email_header_and_text(1, m, text));
  EXPECT_TRUE(text.starts_with("Text")) << text;
  ASSERT_TRUE(email->read_email_header(2, m));
  EXPECT_NE(msg.stored_as, m.msg.stored_as);

  ASSERT_TRUE(email->DeleteMessage(1));
  ASSERT_TRUE(Add(1, 5, "Last", "Last"));
  ASSERT_TRUE(email->read_email_header(3, m));
  EXPECT_EQ(msg.stored_as, m.msg.stored_as);
}

TEST_F(EmailTest, AddMultiMail) {
  UserManager um(helper.config());
  ASSERT_TRUE(um.writeuser(User{}, 2));
  ASSERT_TRUE(um.writeuser(User{}, 3));
  // These deleted records at the end are used again.
  ASSERT_TRUE(Add(1, 4, "Before", "Before"));
  ASSERT_TRUE(Add(1, 4, "Deleted", "Deleted"));
  ASSERT_TRUE(email->DeleteMessage(1));

  EmailData e{};
  e.title = "Title";
  e.text = "Text";
  e.daten = 915192000;
  e.from_user = 1;
  EXPECT_EQ((std::vector<uint16_t>{2, 3}), email->AddMultiMail(e, {2, 3}));
  ASSERT_EQ(3, email->number_of_email_records());
  mailrec m[2]{};
  for (auto i = 0; i < 2; i++) {
    std::string text;
    ASSERT_TRUE(email->read_email_header_and_text(i + 1, m[i], text));
    EXPECT_EQ("Text", text);
    EXPECT_STREQ("Title", m[i].title);
    EXPECT_EQ(i + 2, m[i].touser);
    EXPECT_EQ(0, m[i].tosys);
    EXPECT_EQ(1, m[i].fromuser);
    EXPECT_EQ(915192000u, m[i].daten);
    EXPECT_EQ(status_multimail, m[i].status);
    EXPECT_EQ(1, um.readuser(i + 2).value().email_waiting());
  }
  EXPECT_EQ(m[0].msg.stored_as, m[1].msg.stored_as);
}

TEST_F(EmailTest, SetHasAttachment) {
  ASSERT_TRUE(Add(1, 2, "First", "First"));
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  mailrec m{};
  ASSERT_TRUE(email->read_email_header(1, m));
  ASSERT_TRUE(email->set_has_attachment(1, m, true));
  EXPECT_EQ(status_file, m.status);
  mailrec saved{};
  ASSERT_TRUE(email->read_email_header(1, saved));
  EXPECT_EQ(status_file, saved.status);
  ASSERT_TRUE(email->read_email_header(0, saved));
  EXPECT_EQ(0, saved.status);

  // It keeps the rest of the status, even if that changed after m was read.
  m.status = 0;
  ASSERT_TRUE(email->set_has_attachment(1, m, true));
  EXPECT_EQ(status_file, m.status);
  ASSERT_TRUE(email->set_has_attachment(1, m, false));
  ASSERT_TRUE(email->read_email_header(1, saved));
  EXPECT_EQ(0, saved.status);
}

TEST_F(EmailTest, AddStatus) {
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  mailrec m{};
  ASSERT_TRUE(email->read_email_header(0, m));
  ASSERT_TRUE(email->add_status(0, m, status_seen));
  ASSERT_TRUE(email->add_status(0, m, status_replied));
  EXPECT_EQ(status_seen | status_replied, m.status);
  mailrec saved{};
  ASSERT_TRUE(email->read_email_header(0, saved));
  EXPECT_EQ(m.status, saved.status);
  ASSERT_TRUE(email->DeleteMessage(0));
  EXPECT_FALSE(email->add_status(0, m, status_seen));
}

TEST_F(EmailTest, RemoveDeletedRecords) {
  for (const auto* title : {"one", "two", "three", "four"}) {
    ASSERT_TRUE(Add(1, 2, title, "Text"));
  }
  EXPECT_TRUE(email->RemoveDeletedRecords());
  EXPECT_EQ(4, email->number_of_email_records());
  ASSERT_TRUE(email->DeleteMessage(0));
  ASSERT_TRUE(email->DeleteMessage(2));
  EXPECT_TRUE(email->RemoveDeletedRecords());
  ASSERT_EQ(2, email->number_of_email_records());
  mailrec m{};
  ASSERT_TRUE(email->read_email_header(0, m));
  EXPECT_STREQ("two", m.title);
  ASSERT_TRUE(email->read_email_header(1, m));
  EXPECT_STREQ("four", m.title);

  ASSERT_TRUE(email->DeleteMessage(0));
  ASSERT_TRUE(email->DeleteMessage(1));
  EXPECT_TRUE(email->RemoveDeletedRecords());
  EXPECT_EQ(0, email->number_of_email_records());
}

// New mail uses the record of mail that was deleted.
TEST_F(EmailTest, SetHasAttachment_OtherMailNow) {
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  mailrec m{};
  ASSERT_TRUE(email->read_email_header(0, m));
  ASSERT_TRUE(email->DeleteMessage(0));
  EXPECT_FALSE(email->set_has_attachment(0, m, true));
  ASSERT_TRUE(Add(1, 3, "Other", "Other"));
  EXPECT_FALSE(email->set_has_attachment(0, m, true));
  ASSERT_TRUE(email->read_email_header(0, m));
  EXPECT_EQ(0, m.status);
}

TEST_F(EmailTest, RereadHeader) {
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  mailrec m{};
  ASSERT_TRUE(email->read_email_header(0, m));
  auto old = m;
  ASSERT_TRUE(email->set_has_attachment(0, m, true));
  ASSERT_TRUE(email->reread_email_header(0, old));
  EXPECT_EQ(status_file, old.status);

  // New mail uses the record and the text's place.
  ASSERT_TRUE(email->DeleteMessage(0));
  EXPECT_FALSE(email->reread_email_header(0, old));
  ASSERT_TRUE(Add(1, 3, "Other", "Other"));
  EXPECT_FALSE(email->reread_email_header(0, old));
  EXPECT_EQ(2, old.touser);
}

// The user isn't told about mail at logon if the count of mail waiting is wrong.
TEST_F(EmailTest, WaitingCount_WithoutStatusFile) {
  UserManager um(helper.config());
  ASSERT_TRUE(um.writeuser(User{}, 2));
  File::Remove(FilePath(helper.datadir(), STATUS_DAT));
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  EXPECT_EQ(1, um.readuser(2).value().email_waiting());
  EmailData e{};
  e.title = "Title";
  e.text = "Text";
  EXPECT_EQ(std::vector<uint16_t>{2}, email->AddMultiMail(e, {2}));
  EXPECT_EQ(2, um.readuser(2).value().email_waiting());
}

// Mail whose text is saved already, like a carbon copy.
TEST_F(EmailTest, AddRecord) {
  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  ASSERT_TRUE(Add(1, 2, "Deleted", "Deleted"));
  ASSERT_TRUE(email->DeleteMessage(1));
  mailrec copy{};
  ASSERT_TRUE(email->read_email_header(0, copy));
  copy.touser = 3;
  ASSERT_TRUE(email->AddRecord(copy));
  // It uses the record of the deleted mail.
  EXPECT_EQ(2, email->number_of_email_records());
  mailrec m{};
  std::string text;
  ASSERT_TRUE(email->read_email_header_and_text(1, m, text));
  EXPECT_EQ(3, m.touser);
  EXPECT_EQ("Text", text);
}

TEST_F(EmailTest, AddMultiMail_NoUsers) {
  EXPECT_TRUE(email->AddMultiMail(EmailData{}, {}).empty());
  EXPECT_EQ(0, email->number_of_email_records());
}

// The BBS creates an empty data file when it looks for mail and there's none yet.
TEST_F(EmailTest, Open_EmptyDataFileOnly) {
  email.reset();
  ASSERT_TRUE(File::Remove(FilePath(helper.msgsdir(), EMAIL_DAT)));
  email = api->OpenEmail();
  ASSERT_TRUE(email);
  // The new text file starts with an empty GAT, even if no mail is added.
  {
    File file(FilePath(helper.msgsdir(), EMAIL_DAT));
    ASSERT_TRUE(file.Open(File::modeReadOnly | File::modeBinary));
    EXPECT_EQ(GAT_SECTION_SIZE + 75 * 1024, file.length());
    std::vector<gati_t> gat(GAT_NUMBER_ELEMENTS, 1);
    ASSERT_EQ(GAT_SECTION_SIZE, file.Read(gat.data(), GAT_SECTION_SIZE));
    EXPECT_EQ(std::vector<gati_t>(GAT_NUMBER_ELEMENTS), gat);
  }
  EXPECT_TRUE(Add(1, 2, "Title", "Text"));

  // With mail in it, the text is missing.
  email.reset();
  ASSERT_TRUE(File::Remove(FilePath(helper.msgsdir(), EMAIL_DAT)));
  EXPECT_FALSE(api->OpenEmail());
}

// The count used to be set to 0 by adding mail, and to wrap to 255 by deleting it at 0.
TEST_F(EmailTest, WaitingCount) {
  UserManager um(helper.config());
  User u{};
  User::CreateNewUserRecord(&u, 50, 20, 0, 0.1234f, {7, 11, 14, 13, 31, 10, 12, 9, 5, 3},
                            {7, 15, 15, 15, 112, 15, 15, 7, 7, 7});
  ASSERT_TRUE(um.writeuser(&u, 1));
  ASSERT_TRUE(um.writeuser(&u, 2));
  const auto waiting = [&] { return um.readuser(2).value().email_waiting(); };

  ASSERT_TRUE(Add(1, 2, "Title", "Text"));
  EXPECT_EQ(1, waiting());
  ASSERT_TRUE(Add(1, 2, "Title2", "Text2"));
  EXPECT_EQ(2, waiting());
  ASSERT_TRUE(email->DeleteMessage(0));
  EXPECT_EQ(1, waiting());

  u.email_waiting(0);
  ASSERT_TRUE(um.writeuser(&u, 2));
  ASSERT_TRUE(email->DeleteMessage(1));
  EXPECT_EQ(0, waiting());

  u.email_waiting(255);
  ASSERT_TRUE(um.writeuser(&u, 2));
  ASSERT_TRUE(Add(1, 2, "Title3", "Text3"));
  EXPECT_EQ(255, waiting());
}
