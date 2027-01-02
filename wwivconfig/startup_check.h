/**************************************************************************/
/*                                                                        */
/*                  WWIV Initialization Utility Version 5                 */
/*               Copyright (C)2014-2022, WWIV Software Services           */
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

#ifndef INCLUDED_WWIVCONFIG_STARTUP_CHECK_H
#define INCLUDED_WWIVCONFIG_STARTUP_CHECK_H

#include <filesystem>
#include <string>
#include <vector>

namespace wwiv::wwivconfig {

enum class StartupAction { OpenExisting, Initialize, Refuse };

struct StartupCheck {
  StartupAction action{StartupAction::Refuse};
  std::string error;
};

/**
 * Decides whether wwivconfig may run. It must run from the selected BBS
 * directory, and it never creates a new board when there are signs of an
 * existing one in or near that directory. This function only reads the
 * filesystem.
 */
StartupCheck check_startup(const std::filesystem::path& cwd, const std::filesystem::path& bbsdir,
                           const std::vector<std::filesystem::path>& executable_dirs);

/** Directories containing the running program, including those of any symlinks used to run it. */
std::vector<std::filesystem::path> executable_directories(const char* argv0,
                                                          const std::filesystem::path& cwd);

} // namespace wwiv::wwivconfig

#endif
