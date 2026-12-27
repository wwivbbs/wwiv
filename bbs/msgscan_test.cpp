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
#include "bbs/msgscan.h"

#include "bbs/bbs.h"
#include "bbs/bbs_helper.h"
#include "bbs/message_file.h"
#include "bbs/msgbase1.h"
#include "bbs/qwk/qwk_mail_packet.h"
#include "bbs/qwk/qwk_struct.h"
#include "bbs/read_message.h"
#include "bbs/subacc.h"
#include "common/common_helper.h"
#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/message_api_wwiv.h"
#include "sdk/msgapi/message_area.h"
#include "sdk/status.h"
#include "sdk/subxtr.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::strings;

// Moves posts from the sub "general" (key 1) to "tech" (key 2).
class MessageMoveTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    ASSERT_TRUE(helper.files().Mkdir("msgs"));
    a()->init_status_and_instances_for_test();
    a()->init_file_areas_for_test();
    helper.CreateStatusFile();
    a()->config()->max_subs(64);
    Subs subs(a()->config()->datadir(), {}, 0);
    for (const auto* name : {"general", "tech"}) {
      subboard_t s{};
      s.name = name;
      s.filename = name;
      s.maxmsgs = 3;
      s.storage_type = 2;
      subs.add(s);
    }
    ASSERT_TRUE(subs.Save());
    a()->init_message_areas_for_test();
    a()->init_conferences_for_test();
    a()->sess().effective_sl(255);
    a()->usub.clear();
    for (int i = 0; i < 2; i++) {
      usersubrec u{};
      u.keys = std::to_string(i + 1);
      u.subnum = static_cast<int16_t>(i);
      a()->usub.push_back(u);
    }
    a()->set_current_user_sub_num(0);
    ASSERT_TRUE(iscan(0));
    for (const auto* title : {"one", "two", "three"}) {
      AddPost(title);
    }
  }

  void TearDown() override { close_sub(); }

  void AddPost(const std::string& title) {
    postrec p{};
    to_char_array(p.title, title);
    p.owneruser = 1;
    p.daten = 915192000;
    p.qscan = ++qscan_;
    MessageAreaOptions options;
    options.make_room = false;
    ASSERT_TRUE(add_post(p, StrCat("Text of ", title, "\r\nDate\r\n"), options));
  }

  // The titles of the posts in sub, checking that each one's text can be read. Leaves the
  // current sub as it was.
  static std::vector<std::string> Titles(int sub) {
    const auto current = a()->sess().GetCurrentReadMessageArea();
    std::vector<std::string> titles;
    EXPECT_TRUE(iscan1(sub));
    for (int i = 1; i <= a()->GetNumMessagesInCurrentMessageArea(); i++) {
      const auto p = *get_post(i);
      titles.emplace_back(p.title);
      const auto text = readfile(&p.msg, a()->current_sub().filename);
      EXPECT_TRUE(text && text->starts_with(StrCat("Text of ", p.title))) << p.title;
    }
    EXPECT_TRUE(iscan1(current));
    return titles;
  }

  // Answers the sub to move to and whether to delete the original.
  void Move(int& msg_num, const std::string& keys) {
    helper.io()->push_local_keys(keys);
    HandleMessageMove(msg_num);
  }

  using Strings = std::vector<std::string>;
  BbsHelper helper;
  uint32_t qscan_{0};
};

// Other nodes look at the count to see that the posts changed.
TEST_F(MessageMoveTest, DeleteMessage_WithoutText_ChangeIsCounted) {
  {
    DataFile<statusrec_t> f(FilePath(a()->config()->datadir(), STATUS_DAT),
                            File::modeBinary | File::modeCreateFile | File::modeReadWrite);
    const statusrec_t status{};
    ASSERT_TRUE(f && f.Write(0, &status));
  }
  const auto count = [] {
    return a()->status_manager()->get_status()->filechanged(Status::file_change_posts);
  };
  auto p = *get_post(1);
  p.msg.stored_as = 0xffffffff;
  ASSERT_TRUE(open_sub(true));
  write_post(1, &p);
  close_sub();

  const auto start = count();
  delete_message(1);
  EXPECT_NE(start, count());
  EXPECT_EQ((Strings{"two", "three"}), Titles(0));
}

TEST_F(MessageMoveTest, DeleteOriginal) {
  auto msg_num = 2;
  Move(msg_num, "2Y");
  EXPECT_EQ(0, a()->sess().GetCurrentReadMessageArea());
  EXPECT_EQ((Strings{"one", "three"}), Titles(0));
  EXPECT_EQ((Strings{"two"}), Titles(1));
  // The post after the one that was moved, as before.
  EXPECT_EQ(2, msg_num);
}

TEST_F(MessageMoveTest, KeepOriginal) {
  auto msg_num = 2;
  Move(msg_num, "2N");
  EXPECT_EQ((Strings{"one", "two", "three"}), Titles(0));
  EXPECT_EQ((Strings{"two"}), Titles(1));
  EXPECT_EQ(2, msg_num);
}

// The original used to be deleted before the copy was saved, so this lost the post.
TEST_F(MessageMoveTest, SaveFails_KeepsOriginal) {
  // The other sub's text file can't be opened.
  std::filesystem::create_directories(a()->config()->msgsdir() / "tech.dat");
  auto msg_num = 2;
  Move(msg_num, "2Y");
  EXPECT_EQ(0, a()->sess().GetCurrentReadMessageArea());
  EXPECT_EQ((Strings{"one", "two", "three"}), Titles(0));
  EXPECT_EQ(Strings{}, Titles(1));
  EXPECT_EQ(2, msg_num);
}

// A post whose text has no author and date lines can't be moved, but isn't lost either.
TEST_F(MessageMoveTest, DamagedText_KeepsOriginal) {
  auto p = *get_post(2);
  ASSERT_TRUE(savefile("Text of two\r\nonly body", &p.msg, a()->current_sub().filename));
  ASSERT_TRUE(open_sub(true));
  write_post(2, &p);
  close_sub();
  auto msg_num = 2;
  Move(msg_num, "2Y");
  EXPECT_EQ((Strings{"one", "two", "three"}), Titles(0));
  EXPECT_EQ(Strings{}, Titles(1));
}

// A move within a full sub must not delete another post to make room.
TEST_F(MessageMoveTest, SameSub_Full) {
  auto msg_num = 2;
  Move(msg_num, "1Y");
  EXPECT_EQ((Strings{"one", "three", "two"}), Titles(0));
}

TEST_F(MessageMoveTest, DeletePost_NotThere) {
  auto gone = *get_post(2);
  gone.daten++;
  auto msg_num = 2;
  EXPECT_FALSE(delete_post(&msg_num, gone));
  EXPECT_EQ((Strings{"one", "two", "three"}), Titles(0));
}

// Scanning a sub whose file can't be opened. These used to leave the user in that sub.
class ScanBusySubTest : public MessageMoveTest {
protected:
  void SetUp() override {
    MessageMoveTest::SetUp();
    // Room for the scan flags and one last read pointer per sub.
    a()->config()->qscn_len(1024);
    a()->sess().InitalizeContext(*a()->config());
    // There is no such directory, so opening or creating the file fails.
    a()->subs().sub(1).filename = "missing/tech";
    ASSERT_FALSE(iscan(1));
    ASSERT_EQ(0, a()->current_user_sub_num());
  }
};

TEST_F(ScanBusySubTest, QScan_RestoresCurrentSub) {
  auto nextsub = true;
  qscan(1, nextsub);
  EXPECT_EQ(0, a()->current_user_sub_num());
}

TEST_F(ScanBusySubTest, QwkGatherSub_RestoresCurrentSub) {
  wwiv::bbs::qwk::qwk_state state{};
  wwiv::bbs::qwk::qwk_gather_sub(1, &state);
  EXPECT_EQ(0, a()->current_user_sub_num());
}

// Commands that act on a post do nothing before one has been read.
TEST_F(MessageMoveTest, ScanPrompt_NothingRead) {
  helper.io()->push_local_keys("W\rV\rQ\r");
  auto next_sub = false;
  scan(0, MsgScanOption::SCAN_OPTION_READ_PROMPT, next_sub, true);
  EXPECT_EQ(3, a()->GetNumMessagesInCurrentMessageArea());
}

// A centered line can be wider than the screen.
TEST_F(MessageMoveTest, DisplayMessageText_CenteredLineTooWide) {
  a()->user()->screen_width(40);
  auto next = false;
  const std::string text(50, 'x');
  helper.io()->Clear();
  display_message_text("\x02" + text + "\r\n", &next);
  EXPECT_TRUE(helper.io()->captured().contains('x'));
}

// Another node changes the sub while this one is on a post.
class OtherNodeTest : public MessageMoveTest {
protected:
  // Deletes a post without this node knowing, as another node does.
  static void DeleteOnOtherNode(int msg_num) {
    msgapi::WWIVMessageApi api({}, *a()->config(), {}, new msgapi::NullLastReadImpl());
    ASSERT_TRUE(api.Open(a()->current_sub(), -1)->DeleteMessage(msg_num));
  }
};

TEST_F(OtherNodeTest, Resynch_EarlierPostDeleted) {
  auto msg_num = 2;
  ASSERT_STREQ("two", get_post(msg_num)->title);
  DeleteOnOtherNode(1);
  EXPECT_TRUE(resynch(&msg_num, nullptr));
  EXPECT_EQ(1, msg_num);
  EXPECT_STREQ("two", get_post(msg_num)->title);
  EXPECT_EQ(2, a()->GetNumMessagesInCurrentMessageArea());
}

TEST_F(OtherNodeTest, Resynch_LastPostMoves) {
  auto msg_num = 3;
  ASSERT_STREQ("three", get_post(msg_num)->title);
  DeleteOnOtherNode(1);
  EXPECT_TRUE(resynch(&msg_num, nullptr));
  EXPECT_EQ(2, msg_num);
}

TEST_F(OtherNodeTest, Resynch_PostDeleted) {
  auto msg_num = 2;
  ASSERT_STREQ("two", get_post(msg_num)->title);
  DeleteOnOtherNode(2);
  EXPECT_FALSE(resynch(&msg_num, nullptr));
  // The one before it, so that the next one is the post that followed it.
  EXPECT_EQ(1, msg_num);
}

TEST_F(OtherNodeTest, Resynch_AllDeleted) {
  auto msg_num = 1;
  ASSERT_STREQ("one", get_post(msg_num)->title);
  for (auto i = 0; i < 3; i++) {
    DeleteOnOtherNode(1);
  }
  EXPECT_FALSE(resynch(&msg_num, nullptr));
  EXPECT_EQ(0, msg_num);
}

TEST_F(OtherNodeTest, Move_EarlierPostDeleted) {
  auto msg_num = 2;
  ASSERT_STREQ("two", get_post(msg_num)->title);
  DeleteOnOtherNode(1);
  Move(msg_num, "2Y");
  EXPECT_EQ((Strings{"three"}), Titles(0));
  EXPECT_EQ((Strings{"two"}), Titles(1));
}

// It used to move the post that took its number.
TEST_F(OtherNodeTest, Move_PostDeleted) {
  auto msg_num = 2;
  ASSERT_STREQ("two", get_post(msg_num)->title);
  DeleteOnOtherNode(2);
  Move(msg_num, "2Y");
  EXPECT_EQ((Strings{"one", "three"}), Titles(0));
  EXPECT_EQ(Strings{}, Titles(1));
}

// Deleting the only post used to leave resynch looking for it after a new one was posted.
TEST_F(MessageMoveTest, Resynch_NewPostAfterDeletingAll) {
  for (auto i = 0; i < 3; i++) {
    auto msg_num = 1;
    const auto p = *get_post(msg_num);
    ASSERT_TRUE(delete_post(&msg_num, p));
  }
  AddPost("four");
  auto msg_num = 1;
  EXPECT_TRUE(resynch(&msg_num, nullptr));
  EXPECT_EQ(1, msg_num);
}

TEST_F(OtherNodeTest, Resynch_NewPostAfterAllDeleted) {
  auto msg_num = 1;
  ASSERT_STREQ("one", get_post(msg_num)->title);
  for (auto i = 0; i < 3; i++) {
    DeleteOnOtherNode(1);
  }
  EXPECT_FALSE(resynch(&msg_num, nullptr));
  AddPost("four");
  msg_num = 1;
  EXPECT_TRUE(resynch(&msg_num, nullptr));
  EXPECT_EQ(1, msg_num);
}

// Another node deletes post 2 while this one waits for a command at it. The extra keys let the
// reader finish if it ignores the first ones.
class PostDeletedAtPromptTest : public OtherNodeTest {
protected:
  void SetUp() override {
    OtherNodeTest::SetUp();
    // Room for the scan flags and one last read pointer per sub.
    a()->config()->qscn_len(1024);
    a()->sess().InitalizeContext(*a()->config());
  }

  // Returns what the reader displayed.
  std::string Scan(MsgScanOption option, const std::string& keys) {
    helper.io()->before_next_local_key([] { DeleteOnOtherNode(2); });
    helper.io()->push_local_keys(keys);
    helper.io()->Clear();
    next_sub_ = true;
    scan(2, option, next_sub_, false);
    return helper.io()->captured();
  }

  static constexpr auto DELETED = "That message has been deleted";
  bool next_sub_{true};
};

TEST_F(PostDeletedAtPromptTest, Prompt_Quit) {
  const auto out = Scan(MsgScanOption::SCAN_OPTION_READ_PROMPT, "Q\rQ\r");
  EXPECT_FALSE(out.contains(DELETED)) << out;
  EXPECT_FALSE(next_sub_);
}

TEST_F(PostDeletedAtPromptTest, Prompt_MessageNumber) {
  const auto out = Scan(MsgScanOption::SCAN_OPTION_READ_PROMPT, "1\rQ\rQ\r");
  EXPECT_FALSE(out.contains(DELETED)) << out;
  EXPECT_TRUE(out.contains("Text of one")) << out;
}

// Enter reads the post that followed the deleted one.
TEST_F(PostDeletedAtPromptTest, Prompt_Enter) {
  const auto out = Scan(MsgScanOption::SCAN_OPTION_READ_PROMPT, "\rQ\rQ\r");
  EXPECT_FALSE(out.contains(DELETED)) << out;
  EXPECT_TRUE(out.contains("Text of three")) << out;
}

// A command about the post must not act on the one that took its number.
TEST_F(PostDeletedAtPromptTest, Prompt_Delete) {
  const auto out = Scan(MsgScanOption::SCAN_OPTION_READ_PROMPT, "D\rQ\r");
  EXPECT_TRUE(out.contains(DELETED)) << out;
  EXPECT_EQ((Strings{"one", "three"}), Titles(0));
}

TEST_F(PostDeletedAtPromptTest, FullScreen_Quit) {
  a()->user()->set_flag(User::fullScreenReader);
  const auto out = Scan(MsgScanOption::SCAN_OPTION_READ_MESSAGE, "QYQY");
  EXPECT_FALSE(out.contains(DELETED)) << out;
  EXPECT_FALSE(next_sub_);
}

TEST_F(PostDeletedAtPromptTest, FullScreen_Delete) {
  a()->user()->set_flag(User::fullScreenReader);
  const auto out = Scan(MsgScanOption::SCAN_OPTION_READ_MESSAGE, "D QY");
  EXPECT_TRUE(out.contains(DELETED)) << out;
  EXPECT_EQ((Strings{"one", "three"}), Titles(0));
}

// Deleting and adding while the sub is open, as posting to a full sub does.
TEST_F(MessageMoveTest, OpenSub_DeleteAndAdd) {
  ASSERT_TRUE(open_sub(true));
  delete_message(1);
  EXPECT_EQ(2, a()->GetNumMessagesInCurrentMessageArea());
  AddPost("four");
  EXPECT_EQ(3, a()->GetNumMessagesInCurrentMessageArea());
  auto p = *get_post(2);
  EXPECT_STREQ("three", p.title);
  to_char_array(p.title, "THREE");
  write_post(2, &p);
  close_sub();
  ASSERT_TRUE(iscan1(0));
  EXPECT_STREQ("two", get_post(1)->title);
  EXPECT_STREQ("THREE", get_post(2)->title);
  EXPECT_STREQ("four", get_post(3)->title);
}

TEST_F(MessageMoveTest, ReadLastRead) {
  EXPECT_EQ(3u, WWIVReadLastRead(0));
  // It makes the sub if it's missing, and says 1 if there are no posts.
  const auto path = FilePath(a()->config()->datadir(), "tech.sub");
  File::Remove(path);
  EXPECT_EQ(1u, WWIVReadLastRead(1));
  EXPECT_TRUE(File::Exists(path));
  EXPECT_EQ(1u, WWIVReadLastRead(1));
  ASSERT_TRUE(iscan1(1));
  EXPECT_EQ(0, a()->GetNumMessagesInCurrentMessageArea());
}

// There's no post to read, but callers use what this returns without checking it.
TEST_F(MessageMoveTest, GetPost_EmptySub) {
  ASSERT_TRUE(iscan1(1));
  EXPECT_EQ(nullptr, get_post(0));
  const auto* p = get_post(1);
  ASSERT_NE(nullptr, p);
  EXPECT_EQ("", std::string(p->title));
}
