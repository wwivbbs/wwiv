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
#include "wwivconfig/archiver_check.h"

#include "core/file.h"
#include "core/os.h"
#include "core/strings.h"
#include "sdk/files/arc.h"

#include <cstring>
#include <filesystem>
#include <system_error>

#ifndef _WIN32
#include <unistd.h>
#endif

using namespace wwiv::core;
using namespace wwiv::strings;

namespace wwiv::wwivconfig {

namespace {

constexpr size_t kMaxWarningLineLength = 72;

#ifdef _WIN32
// True if the path ends in an extension that Windows can run directly.
bool has_windows_executable_extension(const std::filesystem::path& p) {
  const auto ext = ToStringLowerCase(p.extension().string());
  return ext == ".exe" || ext == ".com" || ext == ".bat" || ext == ".cmd";
}
#endif

// True if 'p' is a regular file that can be run as it is named.
bool is_runnable_file(const std::filesystem::path& p) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(p, ec)) {
    return false;
  }
#ifdef _WIN32
  // Windows does not run a file without an executable extension, even if it
  // exists, and never runs other files such as .txt.
  return has_windows_executable_extension(p);
#else
  // access() checks execute permission for the current user, and honors
  // noexec mounts.
  return ::access(p.c_str(), X_OK) == 0;
#endif
}

// True if 'p', or on Windows 'p' with a known executable extension, is runnable.
bool runnable_with_extensions(const std::filesystem::path& p) {
#ifdef _WIN32
  if (has_windows_executable_extension(p)) {
    return is_runnable_file(p);
  }
  for (const auto* ext : {".exe", ".com", ".bat", ".cmd"}) {
    auto candidate = p;
    candidate += ext;
    if (is_runnable_file(candidate)) {
      return true;
    }
  }
  return false;
#else
  return is_runnable_file(p);
#endif
}

bool has_directory(const std::string& program) {
  return program.find('/') != std::string::npos || program.find('\\') != std::string::npos ||
         std::filesystem::path(program).has_root_name();
}

std::string unquote(std::string s) {
  if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
    return s.substr(1, s.size() - 2);
  }
  return s;
}

// Returns a string from a fixed-size legacy char array that may not be
// NUL-terminated.
template <size_t N> std::string bounded_string(const char (&a)[N]) {
  return std::string(a, strnlen(a, N));
}

// Shortens 's' to fit in 'width' characters, ending with "..." if cut.
std::string shorten(const std::string& s, size_t width) {
  if (s.size() <= width) {
    return s;
  }
  if (width <= 3) {
    return s.substr(0, width);
  }
  return StrCat(s.substr(0, width - 3), "...");
}

// A compression type as shown in a warning, kept short enough for any line.
std::string display_type(const std::string& ctype) { return shorten(ctype, 8); }

void add_line(std::vector<std::string>& lines, const std::string& line) {
  lines.push_back(shorten(line, kMaxWarningLineLength));
}

} // namespace

std::string archiver_program_from_command(std::string_view command) {
  auto s = std::string(command);
  StringTrim(&s);
  if (s.empty()) {
    return {};
  }
  const char quote = s.front();
#ifdef _WIN32
  const bool is_quote = quote == '"';
#else
  const bool is_quote = quote == '"' || quote == '\'';
#endif
  if (is_quote) {
    const auto end = s.find(quote, 1);
    auto program = end == std::string::npos ? s.substr(1) : s.substr(1, end - 1);
    StringTrim(&program);
    return program;
  }
  const auto end = s.find_first_of(" \t");
  return end == std::string::npos ? s : s.substr(0, end);
}

bool archiver_program_found(const std::string& program, std::optional<std::string_view> path_env) {
  if (program.empty()) {
    return false;
  }
  const std::filesystem::path p(program);
  if (has_directory(program)) {
    // networkf runs the archiver from a temp directory, so only an absolute
    // path can be relied on. A relative path is resolved against that temp
    // directory, not the WWIV directory or the directory wwivconfig was
    // started from.
    return p.is_absolute() && runnable_with_extensions(p);
  }

  // A bare program name is looked up on PATH only. Do not check the WWIV
  // directory: on Windows, cmd.exe looks in the current directory (a temp
  // directory here) and then PATH, and on POSIX the shell looks only on PATH.
  const auto path =
      path_env.has_value() ? std::string(*path_env) : wwiv::os::environment_variable("PATH");
#ifdef _WIN32
  constexpr std::string_view delim = ";";
#else
  constexpr std::string_view delim = ":";
#endif
  for (const auto& dir : SplitString(path, delim)) {
    const auto d = unquote(dir);
    if (d.empty()) {
      continue;
    }
    if (runnable_with_extensions(FilePath(d, program))) {
      return true;
    }
  }
  return false;
}

FtnArchiverCheckResult check_ftn_archivers(const std::string& compression_type,
                                           const std::vector<arcrec>& arcs,
                                           std::optional<std::string_view> path_env) {
  FtnArchiverCheckResult result;
  auto ctype = ToStringUpperCase(compression_type);
  StringTrim(&ctype);
  if (ctype == "PKT") {
    // Plain packets are moved, not archived.
    result.compression_type = ctype;
    result.needs_archiver = false;
    return result;
  }
  if (ctype.empty()) {
    // networkf falls back to ZIP when it cannot match the compression type.
    ctype = "ZIP";
  }
  result.compression_type = ctype;

  // Match the Compression setting the way networkf does for outbound bundles:
  // by archiver type, falling back to ZIP when it is blank or has no record.
  auto arc = wwiv::sdk::files::find_arcrec_by_type(arcs, ctype);
  if (!arc && ctype != "ZIP") {
    ctype = "ZIP";
    result.compression_type = ctype;
    arc = wwiv::sdk::files::find_arcrec_by_type(arcs, ctype);
  }
  if (!arc) {
    result.archiver_configured = false;
    return result;
  }

  const auto add_program = archiver_program_from_command(bounded_string(arc->arca));
  const auto extract_program = archiver_program_from_command(bounded_string(arc->arce));
  result.missing_add_command = add_program.empty();
  result.missing_extract_command = extract_program.empty();

  for (const auto& program : {add_program, extract_program}) {
    if (program.empty() || archiver_program_found(program, path_env)) {
      continue;
    }
    bool seen = false;
    for (const auto& m : result.missing_programs) {
      if (iequals(m, program)) {
        seen = true;
        break;
      }
    }
    if (!seen) {
      result.missing_programs.push_back(program);
    }
  }
  return result;
}

std::vector<std::string> ftn_archiver_warning_lines(const FtnArchiverCheckResult& result) {
  if (result.ok()) {
    return {};
  }
  const auto ctype = display_type(result.compression_type);
  std::vector<std::string> lines;

  if (!result.archiver_configured) {
    add_line(lines, StrCat("Warning: Compression ", ctype, " is not configured in"));
    add_line(lines, "A) Archive Configuration.");
    lines.emplace_back("");
    add_line(lines, "Add an archiver for it there, choose a Compression that is");
    add_line(lines, "configured, or set Compression to PKT to send plain packets.");
    return lines;
  }

  if (result.missing_add_command || result.missing_extract_command) {
    std::string which;
    if (result.missing_add_command && result.missing_extract_command) {
      which = "The add and extract commands";
    } else if (result.missing_add_command) {
      which = "The add command";
    } else {
      which = "The extract command";
    }
    const auto verb = (result.missing_add_command && result.missing_extract_command) ? "are" : "is";
    add_line(lines, StrCat("Warning: ", which, " for Compression ", ctype, " ", verb));
    add_line(lines, "empty in A) Archive Configuration.");
  }

  if (!result.missing_programs.empty()) {
    if (!lines.empty()) {
      lines.emplace_back("");
    }
    add_line(lines,
             StrCat("Warning: Compression ", ctype, " needs archiver programs not found on PATH:"));
    for (const auto& m : result.missing_programs) {
      add_line(lines, StrCat("  ", m));
    }
    lines.emplace_back("");
    add_line(lines, "networkf runs archivers from a temporary directory, so the");
    add_line(lines, "programs must be on PATH, or the archiver commands in");
    add_line(lines, "A) Archive Configuration must use their full paths.");
    add_line(lines, "Otherwise, set Compression to PKT to send plain packets.");
  } else {
    lines.emplace_back("");
    add_line(lines, "Set the command in A) Archive Configuration, or set");
    add_line(lines, "Compression to PKT to send plain packets.");
  }
  return lines;
}

} // namespace wwiv::wwivconfig
