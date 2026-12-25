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
#ifndef INCLUDED_SDK_VOTES_H
#define INCLUDED_SDK_VOTES_H

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace wwiv::sdk {

class User;
class UserManager;

struct vote_answer_t {
  std::string text;
  // Number of users who picked this answer.
  int num_votes{0};
};

struct vote_question_t {
  std::string question;
  // Empty if this question isn't in use.
  std::vector<vote_answer_t> answers;

  [[nodiscard]] bool in_use() const noexcept { return !answers.empty(); }
  // Number of users who picked any of the answers.
  [[nodiscard]] int num_votes() const noexcept;
};

/**
 * The voting booth's questions and the number of votes for each answer, in voting.dat.
 *
 * Questions are numbered from 0 to NUM_QUESTIONS - 1. The answer that each user picked is in the
 * user record, as User::votes(question). Answers are numbered from 1, and 0 means that the user
 * hasn't voted.
 *
 * Every method opens the file, and closes it before returning, so changes made by other nodes are
 * seen, and changes made here don't undo them.
 */
class Votes final {
public:
  static constexpr int NUM_QUESTIONS = 20;

  explicit Votes(const std::filesystem::path& datadir);

  /**
   * All NUM_QUESTIONS questions, including the ones that aren't in use. If voting.dat doesn't
   * exist, none are in use.
   */
  [[nodiscard]] std::vector<vote_question_t> questions() const;

  /** One question, or nullopt if it isn't in use. */
  [[nodiscard]] std::optional<vote_question_t> question(int question_number) const;

  /**
   * Replaces a question, creating voting.dat if needed, and clears every user's vote on it, so
   * num_votes is saved as 0 for every answer. The user who's online also has a copy of the user
   * record in memory, which the caller has to clear. Use a question with no answers to delete it.
   */
  bool set_question(UserManager& um, int question_number, const vote_question_t& question);

  /**
   * Changes the user's vote on a question. An answer of 0 removes it.
   *
   * This updates the counts in voting.dat, and the vote in user. The caller saves the user record.
   * Returns false, and changes nothing, if there's no such question or answer, or if voting.dat
   * can't be updated.
   */
  bool vote(User& user, int question_number, int answer);

  /**
   * Removes the user's votes on all questions, in voting.dat and in user. The caller saves the
   * user record.
   */
  bool remove_votes(User& user);

  /**
   * Sets the number of votes for every answer from the votes in the user records. Don't use this
   * while users are voting: a vote is counted in voting.dat before the user record is saved, so it
   * can be missed.
   *
   * Returns false if voting.dat doesn't exist or can't be updated, or if there are no users.
   */
  bool recount(const UserManager& um);

private:
  const std::filesystem::path path_;
};

} // namespace wwiv::sdk

#endif
