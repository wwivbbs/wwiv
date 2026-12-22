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
#ifndef INCLUDED_WWIVCONFIG_ARCHIVER_CHECK_H
#define INCLUDED_WWIVCONFIG_ARCHIVER_CHECK_H

#include "sdk/vardec.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wwiv::wwivconfig {

/**
 * Result of checking whether networkf will be able to run the archiver
 * programs for an FTN address's Compression setting.
 */
struct FtnArchiverCheckResult {
  // The Compression setting, uppercased and trimmed. Blank, or a type with no
  // matching archiver record, becomes "ZIP", the same fallback networkf uses.
  std::string compression_type;
  // False for "PKT", which sends plain packets and needs no archiver.
  bool needs_archiver{true};
  // False when no archiver record in A) Archive Configuration matches
  // compression_type, including the ZIP fallback.
  bool archiver_configured{true};
  // True when the matching archiver record has an empty add (arca) command.
  bool missing_add_command{false};
  // True when the matching archiver record has an empty extract (arce) command.
  bool missing_extract_command{false};
  // The add and extract programs that networkf will not be able to run, in
  // command-line order, without duplicates.
  std::vector<std::string> missing_programs;

  // True when nothing needs to be reported to the sysop.
  [[nodiscard]] bool ok() const {
    return !needs_archiver || (archiver_configured && !missing_add_command &&
                               !missing_extract_command && missing_programs.empty());
  }
};

/**
 * Returns the program name (the first word, or the quoted first word) from an
 * archiver command line such as 'zip -j "%1" %2' or '"C:\Tools\7z.exe" a %1'.
 * Returns an empty string if the command line is empty.
 */
std::string archiver_program_from_command(std::string_view command);

/**
 * Returns true if networkf can run 'program' from an archiver command line.
 *
 * networkf changes into the network's temp inbound or temp outbound directory
 * before it runs the archiver with system(), so a bare program name such as
 * 'unzip' is only found on PATH, not in the WWIV directory. A program that
 * contains a directory separator must be an absolute path; a relative path
 * would be resolved against that temp directory, so it is never found.
 *
 * On Windows, only files with a .exe, .com, .bat, or .cmd extension count,
 * and those extensions are also tried when the program has no extension. On
 * POSIX, the current user must be able to execute the file.
 *
 * path_env is the PATH to search. When it is std::nullopt, the PATH
 * environment variable is used.
 */
bool archiver_program_found(const std::string& program,
                            std::optional<std::string_view> path_env = std::nullopt);

/**
 * Checks the archiver programs that the FTN compression type needs.
 *
 * compression_type is the per-address Compression setting. "PKT" sends plain
 * packets and needs no archiver. An empty value, or a type with no matching
 * archiver record, falls back to ZIP, the same way networkf does.
 *
 * path_env is the PATH to search. When it is std::nullopt, the PATH
 * environment variable is used.
 */
FtnArchiverCheckResult check_ftn_archivers(const std::string& compression_type,
                                           const std::vector<arcrec>& arcs,
                                           std::optional<std::string_view> path_env = std::nullopt);

/**
 * Returns the lines of the warning to show for the result of
 * check_ftn_archivers(), or an empty vector when nothing is wrong. Every
 * line is at most 72 characters long.
 */
std::vector<std::string> ftn_archiver_warning_lines(const FtnArchiverCheckResult& result);

} // namespace wwiv::wwivconfig

#endif
