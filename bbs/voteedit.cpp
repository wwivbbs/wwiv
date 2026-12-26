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
#include "bbs/voteedit.h"

#include "bbs/bbs.h"
#include "bbs/bbsutl.h"
#include "bbs/utility.h"
#include "common/context.h"
#include "common/input.h"
#include "common/output.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/printf.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/names.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"
#include "sdk/votes.h"

#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

// The most answers that a question can have.
static constexpr int MAX_ANSWERS = 19;

static void print_questions(const Votes& votes) {
  auto abort = false;
  auto num = 0;
  for (const auto& q : votes.questions()) {
    if (abort) {
      break;
    }
    bout.bpla(fmt::sprintf("|#2%2d|#7) |#1%s", ++num,
                           q.in_use() ? q.question : ">>> NO QUESTION <<<"),
              &abort);
  }
  bout.nl();
  if (abort) {
    bout.nl();
  }
}

static void set_question(Context& ctx, Votes& votes, int question_number) {
  vote_question_t q;
  bout.outstr("|#7Enter new question or just press [|#1Enter|#7] for none.\r\n: ");
  q.question = bin.input_text(75);
  bout.nl();
  if (q.question.empty()) {
    bout.print("|#6Delete Question #{}, Are you sure? ", question_number + 1);
    if (!bin.yesno()) {
      return;
    }
  } else {
    bout.outstr("|#5Enter answer choices, Enter a blank line when finished.");
    bout.nl(2);
    while (size_int(q.answers) < MAX_ANSWERS) {
      bout.print("|#2{}|#7: ", size_int(q.answers) + 1);
      const auto answer = bin.input_text(63);
      if (answer.empty()) {
        break;
      }
      q.answers.push_back({answer});
    }
    if (!q.in_use()) {
      // Saving it would delete the old question, and everyone's votes on it.
      bout.outstr("|#6A question needs at least one answer. Nothing was changed.\r\n");
      return;
    }
  }

  if (!votes.set_question(*a()->users(), question_number, q)) {
    bout.outstr("|#6Unable to save the question.\r\n");
    return;
  }
  // Otherwise the old vote comes back when this user's record is saved.
  ctx.u().votes(question_number, 0);
}

void ivotes(Context& ctx) {
  Votes votes(ctx.config().datadir());
  while (!ctx.session_context().hangup()) {
    print_questions(votes);
    bout.nl();
    bout.outstr("|#2Which (Q=Quit) ? ");
    const auto s = bin.input(2);
    if (s == "Q") {
      return;
    }
    if (const auto num = to_number<int>(s); num > 0 && num <= Votes::NUM_QUESTIONS) {
      set_question(ctx, votes, num - 1);
    }
  }
}

void voteprint(Context& ctx) {
  // Everyone who has voted, in the order of the user list.
  struct voter_t {
    std::string name;
    User user;
  };
  std::vector<voter_t> voters;
  for (const auto& n : a()->names()->names_vector()) {
    if (const auto user = a()->users()->readuser(n.number)) {
      voters.push_back({StrCat(n.name, " #", n.number), *user});
    }
  }

  File file(FilePath(ctx.config().gfilesdir(), VOTING_TXT));
  if (const auto r = file.Open(File::modeReadWrite | File::modeBinary | File::modeCreateFile |
                               File::modeTruncate);
      !r) {
    LOG(ERROR) << "Unable to open " << file << ": " << r.error().message();
    return;
  }
  file.Write(StrCat("Voting results as of ", fulldate(), "\r\n\r\n"));

  const auto questions = Votes(ctx.config().datadir()).questions();
  for (auto i = 0; i < size_int(questions); i++) {
    const auto& q = at(questions, i);
    if (!q.in_use()) {
      continue;
    }
    bout.outstr(q.question);
    bout.nl();
    file.Write(StrCat("\r\n", q.question, "\r\n"));
    auto answer_num = 0;
    for (const auto& answer : q.answers) {
      ++answer_num;
      file.Write(StrCat("     ", answer.text, "\r\n"));
      for (const auto& v : voters) {
        if (v.user.votes(i) == answer_num) {
          file.Write(StrCat("          ", v.name, "\r\n"));
        }
      }
    }
  }
}
