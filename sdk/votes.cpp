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
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/filenames.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"

#include <algorithm>
#include <iterator>

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::sdk {

// WWIV 4.x creates voting.dat with one more record than it uses, and ignores the last one.
static constexpr int NUM_RECORDS = Votes::NUM_QUESTIONS + 1;

static bool valid_question(int question_number) {
  return question_number >= 0 && question_number < Votes::NUM_QUESTIONS;
}

static int num_answers(const votingrec& v) {
  return std::min<int>(v.numanswers, std::ssize(v.responses));
}

static vote_question_t from_record(const votingrec& v) {
  vote_question_t q;
  q.question = from_char_array(v.question);
  for (auto i = 0; i < num_answers(v); i++) {
    const auto& r = v.responses[i];
    q.answers.push_back({std::string(from_char_array(r.response)), r.numresponses});
  }
  return q;
}

static votingrec to_record(const vote_question_t& q) {
  votingrec v{};
  to_char_array(v.question, q.question);
  v.numanswers = static_cast<uint8_t>(std::min(std::size(q.answers), std::size(v.responses)));
  for (auto i = 0; i < v.numanswers; i++) {
    to_char_array(v.responses[i].response, q.answers[i].text);
    v.responses[i].numresponses = static_cast<uint16_t>(q.answers[i].num_votes);
  }
  return v;
}

// Takes back a vote for answer, if it's one of the answers.
static void remove_vote(votingrec& v, int answer) {
  if (answer < 1 || answer > num_answers(v)) {
    return;
  }
  // The count can be too low, since WWIV 5 didn't use to save it when a user voted.
  if (auto& r = v.responses[answer - 1]; r.numresponses > 0) {
    --r.numresponses;
  }
}

int vote_question_t::num_votes() const noexcept {
  auto total = 0;
  for (const auto& a : answers) {
    total += a.num_votes;
  }
  return total;
}

Votes::Votes(const std::filesystem::path& datadir) : path_(FilePath(datadir, VOTING_DAT)) {}

std::vector<vote_question_t> Votes::questions() const {
  std::vector<votingrec> records;
  if (DataFile<votingrec> file(path_, File::modeReadOnly | File::modeBinary); file) {
    if (!file.ReadVector(records, NUM_QUESTIONS)) {
      LOG(ERROR) << "Unable to read " << path_;
      records.clear();
    }
  }
  std::vector<vote_question_t> result;
  result.reserve(NUM_QUESTIONS);
  for (const auto& v : records) {
    result.push_back(from_record(v));
  }
  result.resize(NUM_QUESTIONS);
  return result;
}

std::optional<vote_question_t> Votes::question(int question_number) const {
  if (!valid_question(question_number)) {
    return std::nullopt;
  }
  auto q = questions()[question_number];
  if (!q.in_use()) {
    return std::nullopt;
  }
  return q;
}

bool Votes::set_question(UserManager& um, int question_number, const vote_question_t& question) {
  if (!valid_question(question_number)) {
    return false;
  }
  {
    DataFile<votingrec> file(path_,
                             File::modeReadWrite | File::modeBinary | File::modeCreateFile);
    if (!file) {
      LOG(ERROR) << "Unable to open " << path_;
      return false;
    }
    if (const auto num = file.number_of_records(); num < NUM_RECORDS) {
      const std::vector<votingrec> unused(static_cast<size_t>(NUM_RECORDS - num));
      if (!file.Seek(num) || !file.WriteVector(unused)) {
        LOG(ERROR) << "Unable to write to " << path_;
        return false;
      }
    }
    const auto v = to_record(question);
    if (!file.Write(question_number, &v)) {
      LOG(ERROR) << "Unable to write to " << path_;
      return false;
    }
  }

  const auto num_users = um.num_user_records();
  for (auto user_number = 1; user_number <= num_users; user_number++) {
    if (auto u = um.readuser(user_number); u && u->votes(question_number) != 0) {
      u->votes(question_number, 0);
      um.writeuser(u, user_number);
    }
  }
  return true;
}

bool Votes::vote(User& user, int question_number, int answer) {
  if (!valid_question(question_number)) {
    return false;
  }
  // Opening it for writing keeps other nodes out until this is done.
  DataFile<votingrec> file(path_, File::modeReadWrite | File::modeBinary);
  if (!file) {
    LOG(ERROR) << "Unable to open " << path_;
    return false;
  }
  votingrec v{};
  if (question_number >= file.number_of_records() || !file.Read(question_number, &v)) {
    return false;
  }
  if (num_answers(v) == 0 || answer < 0 || answer > num_answers(v)) {
    return false;
  }
  remove_vote(v, user.votes(question_number));
  if (answer != 0) {
    ++v.responses[answer - 1].numresponses;
  }
  if (!file.Write(question_number, &v)) {
    LOG(ERROR) << "Unable to write to " << path_;
    return false;
  }
  user.votes(question_number, answer);
  return true;
}

bool Votes::remove_votes(User& user) {
  auto ok = true;
  if (DataFile<votingrec> file(path_, File::modeReadWrite | File::modeBinary); file) {
    for (auto i = 0; i < NUM_QUESTIONS && i < file.number_of_records(); i++) {
      if (user.votes(i) == 0) {
        continue;
      }
      votingrec v{};
      if (!file.Read(i, &v)) {
        ok = false;
        continue;
      }
      remove_vote(v, user.votes(i));
      ok = file.Write(i, &v) && ok;
    }
  }
  for (auto i = 0; i < NUM_QUESTIONS; i++) {
    user.votes(i, 0);
  }
  if (!ok) {
    LOG(ERROR) << "Unable to update " << path_;
  }
  return ok;
}

bool Votes::recount(const UserManager& um) {
  DataFile<votingrec> file(path_, File::modeReadWrite | File::modeBinary);
  if (!file) {
    LOG(ERROR) << "Unable to open " << path_;
    return false;
  }
  std::vector<votingrec> records;
  if (!file.ReadVector(records, NUM_QUESTIONS)) {
    LOG(ERROR) << "Unable to read " << path_;
    return false;
  }
  const auto num_users = um.num_user_records();
  if (num_users < 1) {
    // Don't erase the counts because the user list is missing.
    LOG(ERROR) << "There are no users to count the votes of.";
    return false;
  }

  for (auto& v : records) {
    for (auto& r : v.responses) {
      r.numresponses = 0;
    }
  }
  for (auto user_number = 1; user_number <= num_users; user_number++) {
    const auto user = um.readuser(user_number, UserManager::mask::non_deleted);
    if (!user) {
      continue;
    }
    for (auto i = 0; i < stl::size_int(records); i++) {
      auto& v = records[i];
      if (const auto answer = user->votes(i); answer >= 1 && answer <= num_answers(v)) {
        ++v.responses[answer - 1].numresponses;
      }
    }
  }
  if (!file.Seek(0) || !file.WriteVector(records)) {
    LOG(ERROR) << "Unable to write to " << path_;
    return false;
  }
  return true;
}

} // namespace wwiv::sdk
