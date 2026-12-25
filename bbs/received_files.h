/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services              */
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
#ifndef INCLUDED_BBS_RECEIVED_FILES_H
#define INCLUDED_BBS_RECEIVED_FILES_H

#include <filesystem>
#include <vector>

namespace wwiv::bbs {

/**
 * Files an external protocol received keep the name the caller's program
 * sent, in whatever case it used (DOS programs send capitals). WWIV keeps
 * file names on disk in lower case (files::unalign) and looks them up that
 * way, which on a case-sensitive file system misses "BATCHUP.BIN".
 */

/**
 * Renames each file in dir whose name has capitals to its lower case name,
 * unless a file by that name is already there. Does nothing on Windows,
 * where file names don't depend on case. Returns how many were renamed.
 */
int lowercase_received_files(const std::filesystem::path& dir);

/**
 * Whether the file at path exists. If not, and its directory holds a file
 * with the same name in another case, that file is renamed to path first.
 */
bool find_received_file(const std::filesystem::path& path);

/**
 * Moves the file that the caller sent to path. received has the files that
 * arrived, with the names that the caller's program uses. It's the one with
 * the same name as path in any case, or else the only one. Returns false if
 * there's no such file, or it can't be moved.
 */
[[nodiscard]] bool move_received_file(const std::vector<std::filesystem::path>& received,
                                      const std::filesystem::path& path);

} // namespace wwiv::bbs

#endif
