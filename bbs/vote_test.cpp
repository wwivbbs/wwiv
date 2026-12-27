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
#include "bbs/vote.h"
#include "bbs/voteedit.h"

#include "bbs/bbs.h"
#include "bbs/email_fixture.h"
#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"

#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

// These read and write voting.dat directly, to check what's in the file.
class VoteTest : public EmailFixture {
protected:
  void SetUp() override {
    EmailFixture::SetUp();
    MakeSysop();
  }

  static votingrec Question(const std::string& question, const std::vector<std::string>& answers) {
    votingrec v{};
    to_char_array(v.question, question);
    for (const auto& a : answers) {
      to_char_array(v.responses[v.numanswers++].response, a);
    }
    return v;
  }

  // Writes voting.dat with these questions, and the rest of the 20 unused.
  static void WriteQuestions(std::vector<votingrec> questions) {
    questions.resize(20);
    DataFile<votingrec> file(path(), File::modeReadWrite | File::modeBinary | File::modeCreateFile);
    ASSERT_TRUE(file);
    ASSERT_TRUE(file.WriteVector(questions));
  }

  static std::vector<votingrec> ReadQuestions() {
    std::vector<votingrec> result;
    if (DataFile<votingrec> file(path(), File::modeReadOnly | File::modeBinary); file) {
      file.ReadVector(result);
    }
    return result;
  }

  static std::filesystem::path path() {
    return FilePath(a()->config()->datadir(), VOTING_DAT);
  }

  static void SetVote(int user_number, int question, int answer) {
    auto user = ReadUser(user_number);
    user.votes(question, answer);
    a()->users()->writeuser(&user, user_number);
  }

  std::string Vote(const std::string& keys) {
    return Run(keys, [] { vote(a()->context()); });
  }
  std::string Edit(const std::string& keys) {
    return Run(keys, [] { ivotes(a()->context()); });
  }
};

TEST_F(VoteTest, Vote_NoFile) {
  EXPECT_TRUE(Vote("").contains("No voting questions currently."));
}

TEST_F(VoteTest, Vote_NoQuestions) {
  WriteQuestions({});
  EXPECT_TRUE(Vote("").contains("No voting questions currently."));
}

TEST_F(VoteTest, Vote) {
  // Unused questions aren't listed, and don't count in the numbering.
  WriteQuestions({{}, Question("Best color?", {"Red", "Blue"})});
  const auto text = Vote("1Y2Q");
  EXPECT_TRUE(text.contains("Best color?")) << text;
  EXPECT_TRUE(text.contains("No Comment")) << text;
  EXPECT_EQ(2, a()->user()->votes(1));
  // It's saved right away, like the count.
  EXPECT_EQ(2, ReadUser(1).votes(1));
  const auto v = ReadQuestions().at(1);
  EXPECT_EQ(0, v.responses[0].numresponses);
  EXPECT_EQ(1, v.responses[1].numresponses);
}

TEST_F(VoteTest, Vote_Change) {
  auto q = Question("Best color?", {"Red", "Blue"});
  q.responses[0].numresponses = 3;
  WriteQuestions({q});
  a()->user()->votes(0, 1);
  Vote("1Y2Q");
  EXPECT_EQ(2, a()->user()->votes(0));
  const auto v = ReadQuestions().at(0);
  EXPECT_EQ(2, v.responses[0].numresponses);
  EXPECT_EQ(1, v.responses[1].numresponses);
}

TEST_F(VoteTest, Vote_ChangeToNoComment) {
  auto q = Question("Best color?", {"Red", "Blue"});
  q.responses[0].numresponses = 3;
  WriteQuestions({q});
  a()->user()->votes(0, 1);
  Vote("1Y0Q");
  EXPECT_EQ(0, a()->user()->votes(0));
  EXPECT_EQ(2, ReadQuestions().at(0).responses[0].numresponses);
}

TEST_F(VoteTest, Vote_KeepsVoteForWrongAnswer) {
  WriteQuestions({Question("Best color?", {"Red", "Blue"})});
  a()->user()->votes(0, 1);
  Vote("1Y3Q");
  EXPECT_EQ(1, a()->user()->votes(0));
}

TEST_F(VoteTest, Vote_TwoDigitAnswer) {
  WriteQuestions({Question("Pick", {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11"})});
  Vote("1Y11Q");
  EXPECT_EQ(11, a()->user()->votes(0));
}

TEST_F(VoteTest, Vote_OneDigitAnswerOfMany) {
  WriteQuestions({Question("Pick", {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11"})});
  Vote("1Y1\rQ");
  EXPECT_EQ(1, a()->user()->votes(0));
}

TEST_F(VoteTest, Vote_Restricted) {
  WriteQuestions({Question("Best color?", {"Red", "Blue"})});
  a()->user()->set_restrict(User::restrictVote);
  // Shows the results, but doesn't ask.
  EXPECT_FALSE(Vote("1Q").contains("Change it?"));
}

// The answer that the user picked is gone.
TEST_F(VoteTest, Vote_OldAnswerOutOfRange) {
  WriteQuestions({Question("Best color?", {"Red", "Blue"})});
  a()->user()->votes(0, 7);
  Vote("1Y1Q");
  EXPECT_EQ(1, a()->user()->votes(0));
  EXPECT_EQ(1, ReadQuestions().at(0).responses[0].numresponses);
}

TEST_F(VoteTest, Edit_NewQuestion) {
  SetVote(2, 1, 1);
  SetVote(3, 0, 1);
  a()->user()->votes(1, 1);
  Edit("2\rBest color?\rRed\rBlue\r\rQ\r");
  const auto questions = ReadQuestions();
  // WWIV 4.x writes one more than it uses.
  ASSERT_EQ(21u, questions.size());
  EXPECT_EQ(0, questions[0].numanswers);
  const auto& v = questions[1];
  EXPECT_STREQ("Best color?", v.question);
  ASSERT_EQ(2, v.numanswers);
  EXPECT_STREQ("Red", v.responses[0].response);
  EXPECT_STREQ("Blue", v.responses[1].response);
  // Everyone can vote again on this question, including the user who's online, but the votes on
  // the others stay.
  EXPECT_EQ(0, ReadUser(2).votes(1));
  EXPECT_EQ(1, ReadUser(3).votes(0));
  EXPECT_EQ(0, a()->user()->votes(1));
}

TEST_F(VoteTest, Edit_NoAnswers_KeepsQuestion) {
  WriteQuestions({Question("Best color?", {"Red", "Blue"})});
  SetVote(2, 0, 1);
  EXPECT_TRUE(Edit("1\rBest food?\r\rQ\r").contains("Nothing was changed."));
  const auto v = ReadQuestions().at(0);
  EXPECT_STREQ("Best color?", v.question);
  EXPECT_EQ(2, v.numanswers);
  EXPECT_EQ(1, ReadUser(2).votes(0));
}

TEST_F(VoteTest, Edit_Delete) {
  WriteQuestions({Question("Best color?", {"Red", "Blue"})});
  SetVote(2, 0, 1);
  Edit("1\r\rNQ\r");
  EXPECT_EQ(2, ReadQuestions().at(0).numanswers);
  EXPECT_EQ(1, ReadUser(2).votes(0));

  const auto text = Edit("1\r\rYQ\r");
  EXPECT_TRUE(text.contains("Best color?")) << text;
  EXPECT_EQ(0, ReadQuestions().at(0).numanswers);
  EXPECT_EQ(0, ReadUser(2).votes(0));
}

TEST_F(VoteTest, Print) {
  WriteQuestions({Question("Best color?", {"Red", "Blue"})});
  SetVote(2, 0, 2);
  const auto gfiles = helper.files().TempDir() / "gfiles";
  std::filesystem::create_directories(gfiles);
  const auto report = FilePath(a()->config()->gfilesdir(), VOTING_TXT);
  {
    // An older, longer report.
    TextFile file(report, "wt");
    ASSERT_TRUE(file.IsOpen());
    file.Write(std::string(2000, 'x'));
  }
  Run("", [] { voteprint(a()->context()); });
  const auto text = TextFile(report, "rb").ReadFileIntoString();
  EXPECT_TRUE(text.starts_with("Voting results as of ")) << text;
  EXPECT_TRUE(text.ends_with(
      "\r\nBest color?\r\n     Red\r\n     Blue\r\n          USER2 #2\r\n")) << text;
}
