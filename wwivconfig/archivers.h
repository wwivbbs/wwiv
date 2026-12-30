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
#ifndef INCLUDED_WWIVCONFIG_ARCHIVERS_H
#define INCLUDED_WWIVCONFIG_ARCHIVERS_H

#include "sdk/config.h"
#include "sdk/vardec.h"
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace wwiv::local::ui {
class UIWindow;
}

// Default archivers for Windows (true) or Unix (false), padded to MAX_ARCS.
std::vector<arcrec> default_archivers(bool windows);
// Platform defaults adapted to the programs on PATH. When 7z is available, use it
// for operations whose native archiver is missing. std::nullopt reads the current PATH.
std::vector<arcrec> default_archivers_for_path(bool windows,
                                               std::optional<std::string_view> path_env);
// Default archivers for the platform this was built for.
std::vector<arcrec> default_archivers();

bool edit_archivers(wwiv::sdk::Config&);
bool create_arcs(wwiv::local::ui::UIWindow* window, const std::filesystem::path& datadir);

#endif
