/**************************************************************************/
/*                                                                        */
/*                  WWIV Initialization Utility Version 5                 */
/*             Copyright (C)1998-2022, WWIV Software Services             */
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
#ifndef INCLUDED_WWIVCONFIG_CONVERT_H
#define INCLUDED_WWIVCONFIG_CONVERT_H

#include "sdk/vardec.h"
#include <filesystem>
#include <string>
#include <vector>

namespace wwiv::local::ui {
  class UIWindow;
}
namespace wwiv::sdk {
class Config430;
}
namespace wwiv::wwivconfig::convert {

enum class ShouldContinue { CONTINUE, EXIT };

enum class config_upgrade_state_t { already_latest, upgraded };

/**
 * Zeroes the reserved fields of a user record during the 5.2.1 upgrade. That
 * includes the password hash fields that now sit where res_gp used to start,
 * so that old contents there do not look like a password hash.
 */
void zero_reserved_user_fields(userrec& u);

bool ensure_offsets_are_updated(local::ui::UIWindow* window, const sdk::Config430&);
bool convert_config_424_to_430(local::ui::UIWindow* window, const std::filesystem::path& config_filename);
config_upgrade_state_t convert_config_to_52(local::ui::UIWindow* window, const std::filesystem::path& config_filename);
int final_wwiv_config_dat_version();

enum class display_file_rename_result_t { renamed, exists, failed };

struct display_file_rename_t {
  std::filesystem::path from;
  std::filesystem::path to;
  display_file_rename_result_t result;
};

/**
 * Renames old-style width display files in dir (<base>.<N>.<ext> for ext ans, b&w or msg)
 * to <base>.c<N>.<ext>. A file whose new name already exists is left alone.
 */
std::vector<display_file_rename_t> rename_width_display_files(const std::filesystem::path& dir);

/**
 * The directories convert_to_v7 renames display files in: gfilesdir, then each menu set
 * directory under menudir and its gfiles directory.
 */
std::vector<std::filesystem::path> display_file_dirs(const std::filesystem::path& gfilesdir,
                                                     const std::filesystem::path& menudir);

ShouldContinue do_wwiv_upgrades(local::ui::UIWindow* window, const std::string& bbsdir);

}

#endif
