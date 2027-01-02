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
#include "wwivconfig/archivers.h"

#include "core/file.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "local_io/wconstants.h" // for MAX_ARCHIVERS
#include "localui/edit_items.h"
#include "localui/input.h"
#include "localui/listbox.h"
#include "localui/wwiv_curses.h"
#include "sdk/filenames.h"
#include "sdk/vardec.h"
#include "wwivconfig/archiver_check.h"
#include <cstring>
#include <filesystem>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::local::ui;
using namespace wwiv::strings;

static void edit_arc(int arc_number, arcrec* a) {
  auto y = 1;
  EditItems items{};

  items.add(new Label("Archiver Name:"), new StringEditItem<char*>(31, a->name, EditLineMode::ALL),
            "Recognizable name you can assign to the archive type", 1, y);
  y++;
  items.add(new Label("Archiver Extension:"),
            new StringEditItem<char*>(3, a->extension, EditLineMode::UPPER_ONLY), 
    "The three letter file extension used by this archive type", 1, y);
  y++;
  items.add(new Label("List Archive:"), new CommandLineItem(49, a->arcl),
    "Command to list the contents of the archive without extracting the files", 1, y);
  y++;
  items.add(new Label("Extract Archive:"), new CommandLineItem(49, a->arce),
    "Command to extract the files to the node's temp directory", 1, y);
  y++;
  items.add(new Label("Add to Archive:"), new CommandLineItem(49, a->arca), 
    "Command to add a file to the archive.", 1, y);
  y++;
  items.add(new Label("Delete from Archive:"), new CommandLineItem(49, a->arcd),
    "Command to delete a file from the archive", 1, y);
  y++;
  items.add(new Label("Comment Archive:"), new CommandLineItem(49, a->arck), 
    "Command to add a comment to the archive. %K means gfiles/comment.txt", 1, y);
  y++;
  items.add(new Label("Test Archive:"), new CommandLineItem(49, a->arct), 
    "Command to test the archive for validity and integrity", 1, y);

  y+=2;
  items.add(new MultilineLabel(R""""(%1 %2 etc. are parameters passed.  Minimum of two on Add and
Extract command lines. For added security, a complete path to
the archiver and extension should be used. i.e.:
c:\bin\arcs\zip.exe -a %1 %2
On Unix, quote %1 so names containing '&' work, e.g. unzip -l "%1".)"""" ), 1, y);

  items.relayout_items_and_labels();
  items.Run(fmt::format("Archiver #{}  {}", arc_number, ((arc_number == 1) ? "(Default)" : "")));
}

std::vector<arcrec> default_archivers(bool windows) {
  std::vector<arcrec> arc;
  arc.emplace_back(arcrec{"Zip", "ZIP", "zip -j \"%1\" %2", "unzip -qq -o -j -C -P \"\" \"%1\" %2",
                          "@internal", "zip -d \"%1\" -@ < BBSADS.TXT",
                          "zip -z \"%1\" < COMMENT.TXT", "unzip -t -P \"\" \"%1\""});
  if (windows) {
    arc.emplace_back(arcrec{"Arj", "ARJ", "arj.exe a \"%1\" %2", "arj.exe e -y \"%1\" %2",
                            "@internal", "arj.exe d \"%1\" !BBSADS.TXT",
                            "arj.exe c \"%1\" -zCOMMENT.TXT", "arj.exe t \"%1\""});
  } else {
    arc.emplace_back(arcrec{"Arj", "ARJ", "arj a \"%1\" %2", "arj e -y \"%1\" %2", "@internal",
                            "arj d \"%1\" !BBSADS.TXT", "arj c \"%1\" -zCOMMENT.TXT",
                            "arj t \"%1\""});
  }
  // Do not use the obsolete RAR -std switch. RAR deletion reads names from @BBSADS.TXT;
  // redirecting stdin without @ would delete every file in the archive.
  // On Unix, unrar handles reading archives because it is installed more often than rar.
  if (windows) {
    arc.emplace_back(arcrec{"Rar", "RAR", "rar.exe a -s- \"%1\" %2",
                            "rar.exe e -inul -o+ -p- -y \"%1\" %2", "rar.exe l -p- \"%1\"",
                            "rar.exe d -p- -y \"%1\" @BBSADS.TXT", "rar.exe c -p- -y -zCOMMENT.TXT \"%1\"",
                            "rar.exe t -p- -y \"%1\""});
  } else {
    arc.emplace_back(arcrec{"Rar", "RAR", "rar a -s- \"%1\" %2",
                            "unrar e -inul -o+ -p- -y \"%1\" %2", "unrar l -p- \"%1\"",
                            "rar d -p- -y \"%1\" @BBSADS.TXT", "rar c -p- -y -zCOMMENT.TXT \"%1\"",
                            "unrar t -p- -y \"%1\""});
  }
  if (windows) {
    arc.emplace_back(arcrec{"Lzh", "LZH", "lha.exe a \"%1\" %2", "lha.exe eo  \"%1\" %2",
                            "@internal", "lha.exe d \"%1\"  < BBSADS.TXT", "", "lha.exe t \"%1\""});
  } else {
    arc.emplace_back(arcrec{"Lzh", "LZH", "lha a \"%1\" %2", "lha eifq \"%1\" %2", "@internal",
                            "lha d \"%1\" < BBSADS.TXT", "", "lha t \"%1\""});
  }

  // PKPAK and PKUNPAK are legacy DOS programs, retained with their original names.
  arc.emplace_back(arcrec{"Pak", "PAK", "pkpak.exe -a \"%1\" %2", "pkunpak.exe -e  \"%1\" %2",
                          "@internal", "pkpak.exe -d \"%1\"  @BBSADS.TXT",
                          "pkpak.exe -c \"%1\" < COMMENT.TXT ", "pkunpak.exe -t \"%1\""});
  arc.emplace_back(arcrec{"Arc", "ARC", "pkpak.exe -a \"%1\" %2", "pkunpak.exe -e  \"%1\" %2",
                          "@internal", "pkpak.exe -d \"%1\"  @BBSADS.TXT",
                          "pkpak.exe -c \"%1\" < COMMENT.TXT ", "pkunpak.exe -t \"%1\""});

  // Append 7z so the existing archiver positions (including saved QWK choices) do not change.
  if (windows) {
    arc.emplace_back(arcrec{"7z", "7Z", "7z.exe a \"%1\" %2", "7z.exe e -y -bd -p\"\" \"%1\" %2",
                            "7z.exe l -p\"\" \"%1\"", "7z.exe d -y -bd \"%1\" @BBSADS.TXT", "",
                            "7z.exe t -y -bd -p\"\" \"%1\""});
  } else {
    arc.emplace_back(arcrec{"7z", "7Z", "7z a \"%1\" %2", "7z e -y -bd -ssc- -p\"\" \"%1\" %2",
                            "7z l -p\"\" \"%1\"", "7z d -y -bd \"%1\" @BBSADS.TXT", "",
                            "7z t -y -bd -p\"\" \"%1\""});
  }

  for (int i = wwiv::stl::size_int(arc); i < MAX_ARCS; i++) {
    arc.emplace_back(arcrec{"New Archiver Name", "EXT", "archive add command",
                            "archive extract command", "archive list command",
                            "archive delete command", "archive comment command",
                            "archive test command"});
  }
  return arc;
}

template <size_t N, size_t M> static void copy_arc_command(char (&to)[N], const char (&from)[M]) {
  static_assert(M <= N, "Archiver command does not fit");
  std::memset(to, 0, N);
  std::memcpy(to, from, M);
  to[N - 1] = '\0';
}

std::vector<arcrec> default_archivers_for_path(bool windows,
                                               std::optional<std::string_view> path_env) {
  auto arc = default_archivers(windows);
  constexpr size_t zip_index = 0, arj_index = 1, rar_index = 2, lzh_index = 3, seven_index = 6;
  const auto found = [&](const char* command) {
    return wwiv::wwivconfig::archiver_program_found(
        wwiv::wwivconfig::archiver_program_from_command(command), path_env);
  };
  const arcrec seven = arc[seven_index];
  if (!found(seven.arce)) {
    return arc;
  }

  auto& zip = arc[zip_index];
  if (!found(zip.arca)) {
    if (windows) {
      copy_arc_command(zip.arca, "7z.exe a -tzip \"%1\" %2");
    } else {
      copy_arc_command(zip.arca, "7z a -tzip \"%1\" %2");
    }
    copy_arc_command(zip.arcd, seven.arcd);
    copy_arc_command(zip.arck, "");
  }
  // Zip's list command remains @internal.
  if (!found(zip.arce)) {
    copy_arc_command(zip.arce, seven.arce);
    copy_arc_command(zip.arct, seven.arct);
  }

  // 7-Zip can extract and test ARJ and LZH archives, but cannot create or modify them.
  for (const auto i : {arj_index, lzh_index}) {
    if (!found(arc[i].arce)) {
      copy_arc_command(arc[i].arce, seven.arce);
      copy_arc_command(arc[i].arct, seven.arct);
    }
  }

  // Check rar.exe on Windows and unrar on Unix, matching the default extract command.
  auto& rar = arc[rar_index];
  if (!found(rar.arce)) {
    copy_arc_command(rar.arce, seven.arce);
    copy_arc_command(rar.arcl, seven.arcl);
    copy_arc_command(rar.arct, seven.arct);
  }
  return arc;
}

std::vector<arcrec> default_archivers() {
#ifdef _WIN32
  return default_archivers(true);
#else
  return default_archivers(false);
#endif
}

bool create_arcs(UIWindow* window, const std::filesystem::path& datadir) {
#ifdef _WIN32
  constexpr bool windows = true;
#else
  constexpr bool windows = false;
#endif
  const auto arc = default_archivers_for_path(windows, std::nullopt);

  File file(FilePath(datadir, ARCHIVER_DAT));
  if (!file.Open(File::modeWriteOnly | File::modeBinary | File::modeCreateFile)) {
    messagebox(window, fmt::format("Couldn't open '{}' for writing.\n", file.full_pathname()));
    return false;
  }
  file.Write(&arc[0], MAX_ARCS * sizeof(arcrec));
  return true;
}

bool edit_archivers(wwiv::sdk::Config& config) {
  arcrec arc[MAX_ARCS];

  File file(FilePath(config.datadir(), ARCHIVER_DAT));
  if (const auto opened = file.Open(File::modeReadWrite | File::modeBinary); !opened) {
    // Only write the defaults when the file is missing, not when it can't be opened.
    if (opened.error() != std::errc::no_such_file_or_directory) {
      LOG(ERROR) << "Unable to open " << file << ": " << opened.error().message();
      return false;
    }
    if (!create_arcs(curses_out->window(), config.datadir())) {
      return false;
    }
    if (const auto r = file.Open(File::modeReadWrite | File::modeBinary); !r) {
      LOG(ERROR) << "Unable to open " << file << ": " << r.error().message();
      return false;
    }
  }
  file.Read(&arc, MAX_ARCS * sizeof(arcrec));

  auto done = false;
  do {
    curses_out->Cls(ACS_CKBOARD);
    std::vector<ListBoxItem> items;
    for (auto& i : arc) {
      items.emplace_back(fmt::format("[{}] {}", i.extension, i.name));
    }
    ListBox list(curses_out->window(), "Select Archiver", items);

    list.selection_returns_hotkey(true);
    list.set_help_items({{"Esc", "Exit"}, {"Enter", "Edit"}});
    if (const auto result = list.Run(); result.type == ListBoxResultType::HOTKEY) {
    } else if (result.type == ListBoxResultType::SELECTION) {
      edit_arc(result.selected + 1, &arc[result.selected]);
    } else if (result.type == ListBoxResultType::NO_SELECTION) {
      done = true;
    }
  } while (!done);

  // seek to beginning of file, write arcrec, close file
  file.Seek(0, File::Whence::begin);
  file.Write(arc, MAX_ARCS * sizeof(arcrec));
  return true;
}
