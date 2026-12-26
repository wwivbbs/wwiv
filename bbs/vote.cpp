/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)1998-2026, WWIV Software Services             */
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

#include "bbs/application.h"
#include "bbs/bbs.h"
#include "bbs/mmkey.h"
#include "common/context.h"
#include "common/input.h"
#include "common/output.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/printf.h"
#include "sdk/config.h"
#include "sdk/status.h"
#include "sdk/user.h"
#include "sdk/votes.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

// The keys that can start a two digit number, when picking a number from 1 to max with mmkey.
static std::set<char> two_digit_keys(int max) {
  std::set<char> keys;
  for (auto i = 1; i <= max / 10; i++) {
    keys.insert(static_cast<char>('0' + i));
  }
  return keys;
}

// Lists the questions. in_use has the number of each one in Votes.
static void print_questions(Context& ctx, const Votes& votes, const std::vector<int>& in_use) {
  bout.cls();
  bout.litebar(StrCat(ctx.config().system_name(), " Voting Questions"));
  const auto questions = votes.questions();
  auto abort = false;
  auto num = 0;
  for (const auto question_number : in_use) {
    if (abort) {
      break;
    }
    bout.bpla(fmt::sprintf("|#6%c |#2%2d|#7) |#1%s",
                           ctx.u().votes(question_number) ? ' ' : '*', ++num,
                           at(questions, question_number).question),
              &abort);
  }
  bout.nl();
  if (abort) {
    bout.nl();
  }
}

// Shows a question and its results. Returns false if the user aborted it.
static bool print_question(const vote_question_t& q, int num) {
  auto abort = false;
  bout.cls();
  bout.bpla(fmt::format("|#5Voting question #{}", num), &abort);
  bout.ansic(1);
  bout.bpla(q.question, &abort);
  bout.nl();

  const auto num_votes = q.num_votes();
  a()->status_manager()->reload_status();
  const auto num_users = std::max(1, a()->status_manager()->user_count());
  bout.bpla(fmt::sprintf("|#9Users voting: |#2%4.1f%%\r\n", num_votes * 100.0 / num_users),
            &abort);
  bout.bpla(" |#20|#9) |#9No Comment", &abort);
  auto answer_num = 0;
  for (const auto& answer : q.answers) {
    if (abort) {
      break;
    }
    bout.bpla(fmt::sprintf("|#2%2d|#9) |#9%-60s   |#3%4d  |#1%5.1f%%", ++answer_num, answer.text,
                           answer.num_votes, answer.num_votes * 100.0 / std::max(1, num_votes)),
              &abort);
  }
  bout.nl();
  if (abort) {
    bout.nl();
  }
  return !abort;
}

// Shows a question, and lets the user vote on it. num is its number in the list.
static void vote_question(Context& ctx, Votes& votes, int num, int question_number) {
  const auto q = votes.question(question_number);
  if (!q || !print_question(*q, num)) {
    return;
  }
  auto& user = ctx.u();
  if (user.restrict_vote() || ctx.session_context().effective_sl() <= 10) {
    return;
  }

  const auto num_answers = size_int(q->answers);
  const auto current = user.votes(question_number);
  bout.outstr("|#9Your vote: |#1");
  bout.outstr(current >= 1 && current <= num_answers ? at(q->answers, current - 1).text
                                                     : "No Comment");
  bout.nl(2);
  bout.outstr("|#5Change it? ");
  if (!bin.yesno()) {
    return;
  }

  bout.print("|#5Which (0-{})? ", num_answers);
  bout.mpl(2);
  auto keys = two_digit_keys(num_answers);
  const auto s = mmkey(keys);
  const auto answer = to_number<int>(s);
  if (answer > num_answers || (answer == 0 && s != "0")) {
    return;
  }
  if (votes.vote(user, question_number, answer)) {
    // The count is already saved. If this waited until logoff, and the user got disconnected in a
    // crash, they could vote twice.
    a()->WriteCurrentUser();
  } else {
    bout.outstr("|#6Unable to save your vote.\r\n");
  }
  bout.nl(2);
}

void vote(Context& ctx) {
  Votes votes(ctx.config().datadir());
  std::vector<int> in_use;
  const auto questions = votes.questions();
  for (auto i = 0; i < size_int(questions); i++) {
    if (at(questions, i).in_use()) {
      in_use.push_back(i);
    }
  }
  if (in_use.empty()) {
    bout.outstr("\r\n\n|#6No voting questions currently.\r\n\n");
    return;
  }

  auto keys = two_digit_keys(size_int(in_use));
  while (!ctx.session_context().hangup()) {
    print_questions(ctx, votes, in_use);
    bout.nl();
    bout.outstr("|#9(|#2Q|#9=|#2Quit|#9) Voting: |#2# |#9: ");
    bout.mpl(2);
    const auto s = mmkey(keys);
    if (s == "Q") {
      return;
    }
    if (const auto num = to_number<int>(s); num > 0 && num <= size_int(in_use)) {
      vote_question(ctx, votes, num, at(in_use, num - 1));
    }
  }
}
