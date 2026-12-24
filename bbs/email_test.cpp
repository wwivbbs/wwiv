/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*              Copyright (C)2014-2022, WWIV Software Services            */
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

#include "bbs/email.h"

#include "bbs/bbs.h"
#include "bbs/bbs_helper.h"
#include "bbs/message_file.h"
#include "core/file.h"
#include "sdk/vardec.h"
#include <string>

using namespace wwiv::core;

TEST(EmailTest, Smoke) {
  EXPECT_EQ("1", fixup_user_entered_email("1"));
  EXPECT_EQ("1@1", fixup_user_entered_email("1@1"));
  EXPECT_EQ("1@1.WWIVNET", fixup_user_entered_email("1@1.WWIVNET"));

  EXPECT_EQ("rushfan@wwiv.us @32767", fixup_user_entered_email("rushfan@wwiv.us @32767"));
  EXPECT_EQ("rushfan@wwiv.us @32767", fixup_user_entered_email("rushfan@wwiv.us"));
  EXPECT_EQ("rushfan (1:1/100) @32765", fixup_user_entered_email("rushfan (1:1/100)"));
  EXPECT_EQ("rushfan (1:1/100) @32765", fixup_user_entered_email("rushfan (1:1/100) @32765"));
}

class DelMailTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    ASSERT_TRUE(helper.files().Mkdir("msgs"));
    a()->init_status_and_instances_for_test();
    a()->init_users_for_test();
  }

  static mailrec NewMail(uint16_t to, const messagerec& msg) {
    mailrec m{};
    m.touser = to;
    m.fromuser = 1;
    m.daten = 915192000;
    m.msg = msg;
    return m;
  }

  BbsHelper helper;
};

// Carbon copies share the text, without status_multimail to say so. Deleting one of them
// used to free the text of the others.
TEST_F(DelMailTest, SharedText_FreedWithTheLastMail) {
  messagerec msg{};
  msg.storage_type = EMAIL_STORAGE;
  ASSERT_TRUE(savefile("Hello\r\n\x1a", &msg, "email"));

  auto file = OpenEmailFile(true);
  ASSERT_TRUE(file->IsOpen());
  for (const uint16_t to : {2, 3}) {
    const auto m = NewMail(to, msg);
    file->Write(&m, sizeof(mailrec));
  }

  // A freed block can still be read until it's used again, so check what the next message
  // saved uses.
  delmail(*file, 0);
  messagerec next{};
  next.storage_type = EMAIL_STORAGE;
  ASSERT_TRUE(savefile("Next\r\n\x1a", &next, "email"));
  EXPECT_NE(msg.stored_as, next.stored_as);
  EXPECT_TRUE(readfile(&msg, "email").value_or("").starts_with("Hello\r\n"));

  delmail(*file, 1);
  ASSERT_TRUE(savefile("Last\r\n\x1a", &next, "email"));
  EXPECT_EQ(msg.stored_as, next.stored_as);
}
