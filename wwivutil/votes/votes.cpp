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
#include "wwivutil/votes/votes.h"

#include "core/command_line.h"
#include "core/file.h"
#include "core/log.h"
#include "core/stl.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/usermanager.h"
#include "sdk/votes.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;

namespace wwiv::wwivutil {

class RecountVotesCommand final : public UtilCommand {
public:
  RecountVotesCommand()
      : UtilCommand("recount", "Recounts the votes for each answer from the user records.") {}

  [[nodiscard]] std::string GetUsage() const override {
    std::ostringstream ss;
    ss << "Usage:   recount [--backup=N]" << std::endl;
    ss << "Example: recount" << std::endl;
    ss << "Take the BBS down first, or votes from users who are online can be missed." << std::endl;
    return ss.str();
  }

  bool AddSubCommands() override {
    add_argument(BooleanCommandLineArgument("backup", "Make a backup of voting.dat first.", true));
    return true;
  }

  int Execute() override {
    const auto& config = *this->config()->config();
    Votes votes(config.datadir());
    const auto before = votes.questions();
    if (std::ranges::none_of(before, &vote_question_t::in_use)) {
      std::cout << "There are no voting questions." << std::endl;
      return 0;
    }
    const auto path = FilePath(config.datadir(), VOTING_DAT);
    if (barg("backup") && !backup_file(path, config.max_backups())) {
      LOG(ERROR) << "Unable to back up " << path;
      return 1;
    }
    if (const UserManager um(config); !votes.recount(um)) {
      LOG(ERROR) << "Unable to recount the votes.";
      return 1;
    }

    const auto after = votes.questions();
    for (auto i = 0; i < size_int(after); i++) {
      const auto& q = at(after, i);
      if (!q.in_use()) {
        continue;
      }
      std::cout << "#" << i + 1 << " " << q.question << std::endl;
      for (auto j = 0; j < size_int(q.answers); j++) {
        const auto& a = at(q.answers, j);
        const auto old_votes = at(at(before, i).answers, j).num_votes;
        std::cout << "    " << a.text << ": " << a.num_votes;
        if (a.num_votes != old_votes) {
          std::cout << " (was " << old_votes << ")";
        }
        std::cout << std::endl;
      }
    }
    return 0;
  }
};

bool VotesCommand::AddSubCommands() {
  add(std::make_unique<RecountVotesCommand>());
  return true;
}

} // namespace wwiv::wwivutil
