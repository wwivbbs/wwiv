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
#include "sdk/votes.h"

#include "core/datafile.h"
#include "core/file.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/sdk_helper.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;

class VotesTest : public testing::Test {
protected:
  VotesTest() : um(helper.config()), votes(helper.config().datadir()) {}

  void SetUp() override {
    for (const auto user_number : {1, 2}) {
      User user;
      user.set_name("USER");
      ASSERT_TRUE(um.writeuser(&user, user_number));
    }
  }

  [[nodiscard]] std::filesystem::path path() const {
    return FilePath(helper.config().datadir(), VOTING_DAT);
  }

  // Changes one record in voting.dat.
  void UpdateRecord(int num, const std::function<void(votingrec&)>& fn) {
    DataFile<votingrec> file(path(), File::modeReadWrite | File::modeBinary);
    votingrec v{};
    ASSERT_TRUE(file.Read(num, &v));
    fn(v);
    ASSERT_TRUE(file.Write(num, &v));
  }

  int num_votes(int question, int answer) const {
    return votes.question(question)->answers.at(answer - 1).num_votes;
  }

  const vote_question_t color{"Best color?", {{"Red"}, {"Blue"}}};
  SdkHelper helper;
  UserManager um;
  Votes votes;
};

TEST_F(VotesTest, NoFile) {
  const auto questions = votes.questions();
  ASSERT_EQ(20u, questions.size());
  EXPECT_TRUE(std::ranges::none_of(questions, &vote_question_t::in_use));
  EXPECT_FALSE(votes.question(0));
  User user;
  EXPECT_FALSE(votes.vote(user, 0, 1));
  EXPECT_EQ(0, user.votes(0));
  // Reading doesn't create it.
  EXPECT_FALSE(File::Exists(path()));
}

TEST_F(VotesTest, SetQuestion) {
  ASSERT_TRUE(votes.set_question(um, 19, color));
  EXPECT_FALSE(votes.question(0));
  const auto q = votes.question(19);
  ASSERT_TRUE(q);
  EXPECT_EQ("Best color?", q->question);
  ASSERT_EQ(2u, q->answers.size());
  EXPECT_EQ("Red", q->answers[0].text);
  EXPECT_EQ("Blue", q->answers[1].text);
  EXPECT_EQ(0, q->num_votes());
  // WWIV 4.x writes 21 records.
  EXPECT_EQ(21 * sizeof(votingrec), std::filesystem::file_size(path()));

  // No answers deletes it.
  ASSERT_TRUE(votes.set_question(um, 19, {}));
  EXPECT_FALSE(votes.question(19));
}

TEST_F(VotesTest, SetQuestion_ClearsUsersVotes) {
  auto user = um.readuser(2);
  ASSERT_TRUE(user);
  user->votes(3, 1);
  user->votes(4, 1);
  um.writeuser(user, 2);
  ASSERT_TRUE(votes.set_question(um, 3, color));
  user = um.readuser(2);
  EXPECT_EQ(0, user->votes(3));
  EXPECT_EQ(1, user->votes(4));
}

// Changing the text of a question also clears the votes, so the old counts can't stay.
TEST_F(VotesTest, SetQuestion_ClearsCounts) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  User user;
  ASSERT_TRUE(votes.vote(user, 0, 1));
  auto q = votes.question(0);
  q->question = "Best colour?";
  ASSERT_TRUE(votes.set_question(um, 0, *q));
  EXPECT_EQ("Best colour?", votes.question(0)->question);
  EXPECT_EQ(0, votes.question(0)->num_votes());
}

TEST_F(VotesTest, SetQuestion_TooLong) {
  vote_question_t q{std::string(200, 'q'), {}};
  q.answers.resize(30, {std::string(200, 'a')});
  ASSERT_TRUE(votes.set_question(um, 0, q));
  ASSERT_TRUE(votes.set_question(um, 1, color));
  const auto actual = votes.question(0);
  EXPECT_EQ(std::string(80, 'q'), actual->question);
  ASSERT_EQ(20u, actual->answers.size());
  EXPECT_EQ(std::string(80, 'a'), actual->answers[19].text);
  EXPECT_EQ("Best color?", votes.question(1)->question);
}

TEST_F(VotesTest, BadQuestionNumber) {
  User user;
  for (const auto num : {-1, 20}) {
    EXPECT_FALSE(votes.set_question(um, num, color));
    EXPECT_FALSE(votes.question(num));
    EXPECT_FALSE(votes.vote(user, num, 1));
  }
}

TEST_F(VotesTest, Vote) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  ASSERT_TRUE(votes.set_question(um, 1, color));
  User u1;
  User u2;
  ASSERT_TRUE(votes.vote(u1, 1, 1));
  ASSERT_TRUE(votes.vote(u2, 1, 1));
  EXPECT_EQ(1, u1.votes(1));
  EXPECT_EQ(2, num_votes(1, 1));
  EXPECT_EQ(0, votes.question(0)->num_votes());

  // Voting the same way again changes nothing.
  ASSERT_TRUE(votes.vote(u1, 1, 1));
  EXPECT_EQ(2, num_votes(1, 1));

  ASSERT_TRUE(votes.vote(u1, 1, 2));
  EXPECT_EQ(2, u1.votes(1));
  EXPECT_EQ(1, num_votes(1, 1));
  EXPECT_EQ(1, num_votes(1, 2));

  ASSERT_TRUE(votes.vote(u1, 1, 0));
  EXPECT_EQ(0, u1.votes(1));
  EXPECT_EQ(1, votes.question(1)->num_votes());
}

TEST_F(VotesTest, Vote_BadAnswer) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  User user;
  ASSERT_TRUE(votes.vote(user, 0, 1));
  EXPECT_FALSE(votes.vote(user, 0, 3));
  EXPECT_FALSE(votes.vote(user, 0, -1));
  // Not in use.
  EXPECT_FALSE(votes.vote(user, 1, 1));
  EXPECT_EQ(1, user.votes(0));
  EXPECT_EQ(1, num_votes(0, 1));
}

// WWIV 5 used to save the user's vote, but not the count.
TEST_F(VotesTest, Vote_CountIsTooLow) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  User user;
  user.votes(0, 1);
  ASSERT_TRUE(votes.vote(user, 0, 2));
  EXPECT_EQ(0, num_votes(0, 1));
  EXPECT_EQ(1, num_votes(0, 2));
}

TEST_F(VotesTest, DamagedRecord) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  UpdateRecord(0, [](votingrec& v) {
    std::ranges::fill(v.question, 'q');
    std::ranges::fill(v.responses[19].response, 'a');
    v.numanswers = 255;
  });
  const auto q = votes.question(0);
  ASSERT_TRUE(q);
  EXPECT_EQ(std::string(81, 'q'), q->question);
  ASSERT_EQ(20u, q->answers.size());
  EXPECT_EQ(std::string(81, 'a'), q->answers[19].text);
  User user;
  EXPECT_FALSE(votes.vote(user, 0, 21));
}

TEST_F(VotesTest, RemoveVotes) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  ASSERT_TRUE(votes.set_question(um, 2, color));
  User u1;
  User u2;
  ASSERT_TRUE(votes.vote(u1, 0, 1));
  ASSERT_TRUE(votes.vote(u2, 0, 1));
  ASSERT_TRUE(votes.vote(u1, 2, 2));
  // The count for this one was never saved.
  u1.votes(1, 5);
  ASSERT_TRUE(votes.remove_votes(u1));
  for (auto i = 0; i < Votes::NUM_QUESTIONS; i++) {
    EXPECT_EQ(0, u1.votes(i)) << i;
  }
  EXPECT_EQ(1, num_votes(0, 1));
  EXPECT_EQ(0, num_votes(2, 2));
}

// Deleting a user used to stop with an exception when the file had fewer questions than the user
// had voted on.
TEST_F(VotesTest, RemoveVotes_ShortFile) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  std::filesystem::resize_file(path(), 2 * sizeof(votingrec));
  User user;
  user.votes(2, 1);
  ASSERT_TRUE(votes.remove_votes(user));
  EXPECT_EQ(0, user.votes(2));
  EXPECT_EQ(2 * sizeof(votingrec), std::filesystem::file_size(path()));
}

TEST_F(VotesTest, DeleteUser) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  auto user = um.readuser(2);
  ASSERT_TRUE(votes.vote(*user, 0, 1));
  um.writeuser(user, 2);
  ASSERT_TRUE(um.delete_user(2));
  EXPECT_EQ(0, num_votes(0, 1));
  EXPECT_EQ(0, um.readuser(2)->votes(0));
}

TEST_F(VotesTest, Recount) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  ASSERT_TRUE(votes.set_question(um, 19, color));
  const auto size = std::filesystem::file_size(path());
  // Neither count is right.
  UpdateRecord(0, [](votingrec& v) { v.responses[0].numresponses = 65535; });
  for (const auto user_number : {1, 2, 3}) {
    User user;
    user.set_name("USER");
    user.votes(0, 2);
    user.votes(19, user_number == 1 ? 1 : 0);
    // There's no such question, or no such answer.
    user.votes(5, 1);
    if (user_number == 1) {
      user.votes(0, 7);
    }
    if (user_number == 3) {
      user.set_inact(User::userDeleted);
    }
    ASSERT_TRUE(um.writeuser(&user, user_number));
  }
  ASSERT_TRUE(votes.recount(um));
  EXPECT_EQ(0, num_votes(0, 1));
  EXPECT_EQ(1, num_votes(0, 2));
  EXPECT_EQ(1, num_votes(19, 1));
  EXPECT_FALSE(votes.question(5));
  EXPECT_EQ(size, std::filesystem::file_size(path()));
}

TEST_F(VotesTest, Recount_NoFile) {
  EXPECT_FALSE(votes.recount(um));
  EXPECT_FALSE(File::Exists(path()));
}

TEST_F(VotesTest, Recount_NoUsers) {
  ASSERT_TRUE(votes.set_question(um, 0, color));
  UpdateRecord(0, [](votingrec& v) { v.responses[0].numresponses = 3; });
  std::filesystem::remove(FilePath(helper.config().datadir(), USER_LST));
  EXPECT_FALSE(votes.recount(um));
  EXPECT_EQ(3, num_votes(0, 1));
}
