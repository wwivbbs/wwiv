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
#include "wwivconfig/protocols.h"

#include "core/datafile.h"
#include "core/file.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/wwivport.h"
#include "fmt/format.h"
#include "localui/edit_items.h"
#include "localui/input.h"
#include "localui/listbox.h"
#include "localui/wwiv_curses.h"
#include "sdk/protocols.h"
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::local::ui;
using namespace wwiv::stl;
using namespace wwiv::strings;
using wwiv::sdk::chain_exec_mode_t;
using wwiv::sdk::protocol_t;
using wwiv::sdk::Protocols;

static std::string prot_name(const std::vector<protocol_t>& externs, int pn) {
  switch (pn) {
  case 1:
    return "ASCII";
  case 2:
    return "Xmodem";
  case 3:
    return "Xmodem-CRC";
  case 4:
    return "Ymodem";
  case 5:
    return "Batch";
  default:
    if (pn > 5 && pn < ssize(externs) + 6) {
      return externs[pn - 6].description;
    }
  }
  return ">NONE<";
}

// Exec modes that make sense for a transfer program. Like chains, the DOS
// interrupt and FOSSIL modes are Windows only; a protocol saved with one
// elsewhere (protocols.json from a Windows BBS) keeps it, rather than the
// toggle quietly turning it into the default.
static std::vector<std::pair<chain_exec_mode_t, std::string>> exec_modes(chain_exec_mode_t current) {
  struct mode_t {
    chain_exec_mode_t mode;
    const char* name;
    bool windows_only;
  };
  static constexpr mode_t all[] = {
      {chain_exec_mode_t::none, "Default (SPAWNOPT[PROT_*] in wwiv.ini)", false},
      {chain_exec_mode_t::dos, "Emulate DOS Interrupts", true},
      {chain_exec_mode_t::fossil, "SyncFoss", true},
      {chain_exec_mode_t::netfoss, "NetFoss", true},
      {chain_exec_mode_t::stdio, "STDIO", false},
      {chain_exec_mode_t::sock_port, "Listen Socket Port (%Z)", false},
      {chain_exec_mode_t::sock_unix, "Listen UNIX Socket (%Z)", false},
      {chain_exec_mode_t::sock_wwivfoss, "WWIVFOSS (Socket Port) (%Z)", false},
  };
#ifdef _WIN32
  constexpr bool windows = true;
#else
  constexpr bool windows = false;
#endif
  std::vector<std::pair<chain_exec_mode_t, std::string>> modes;
  for (const auto& m : all) {
    if (!m.windows_only || windows) {
      modes.emplace_back(m.mode, m.name);
    } else if (m.mode == current) {
      modes.emplace_back(m.mode, std::string(m.name) + " (Windows only)");
    }
  }
  return modes;
}

static void edit_prot(Protocols& protocols, int n) {
  if (n == 5) {
    // This is the "Batch" protocol which has no override.
    return;
  }

  auto& externs = protocols.external();
  auto& over_intern = protocols.internal_overrides();
  protocol_t c;
  if (n >= 6) {
    c = externs[n - 6];
  } else {
    c = over_intern[n - 2];
    c.description = prot_name(externs, n);
  }

  auto y = 1;
  EditItems items{};
  items.add(new Label("Description:"), 1, y);
  if (n >= 4) {
    items.add(new StringEditItem<std::string&>(45, c.description, EditLineMode::ALL), 2, 1);
  } else {
    items.add(new Label(c.description), 2, 1)->set_right_justified(false);
  }
  y++;
  items.add(new Label("Xfer OK code:"), new NumberEditItem<uint16_t>(&c.ok_exit_code), 1, y++);
  items.add(new Label("Exec mode:"), new ToggleEditItem<chain_exec_mode_t>(exec_modes(c.exec_mode), &c.exec_mode),
            "How the program reaches the caller. Socket modes pass the socket as %Z and "
            "always run in binary.",
            1, y++);
  items.add(new Label("Receive command line:"), 1, y);
  items.add(new Label(""), 2, y++);  // hack to fix layout
  items.add(new StringEditItem<std::string&>(70, c.receive_command, EDITLINE_FILENAME_CASE), 1, y++);
  items.add(new Label("Send command line:"), 1, y);
  items.add(new Label(""), 2, y++);  // hack to fix layout
  items.add(new StringEditItem<std::string&>(70, c.send_command, EDITLINE_FILENAME_CASE), 1, y++);
  items.add(new Label("Receive batch command line:"), 1, y);
  items.add(new Label(""), 2, y++);  // hack to fix layout
  const auto receive_batch_pos = y++;
  items.add(new Label("Send batch command line:"), 1, y);
  items.add(new Label(""), 2, y++);  // hack to fix layout
  const auto send_batch_pos = y++;
  // Not else since we want the n >= 4 to be invoked.
  if (n >= 6) {
    items.add(new StringEditItem<std::string&>(70, c.receive_batch_command, EDITLINE_FILENAME_CASE),
              1, receive_batch_pos);
    items.add(new StringEditItem<std::string&>(70, c.send_batch_command, EDITLINE_FILENAME_CASE),
              1, send_batch_pos);
  } else if (n >= 4) {
    items.add(new StringEditItem<std::string&>(70, c.send_batch_command, EDITLINE_FILENAME_CASE),
              1, send_batch_pos);
    items.add(new Label("-- N/A --"), 1, receive_batch_pos)->set_right_justified(false);
  } else {
    items.add(new Label("-- N/A --"), 1, send_batch_pos)->set_right_justified(false);
    items.add(new Label("-- N/A --"), 1, receive_batch_pos)->set_right_justified(false);
  }
  ++y;
  items.add(new MultilineLabel(R""""(%1 = com port baud rate
%2 = port number
%3 = filename to transfer, filename list to send for batch
%4 = modem speed
%5 = filename list to receive for batch UL
%Z = socket (port or path) for the socket exec modes
NOTE: Batch protocols >MUST< correctly support DSZLOG.)""""), 1, y);
//  items.cell(y, 1).colspan_ = 2;
  items.relayout_items_and_labels();
  items.Run("Protocol Configuration");

  if (n >= 6) {
    externs[n - 6] = c;
  } else {
    // As wwivconfig always has: an override is on once it has a command
    // line for something the internal protocol does.
    c.override_internal = !c.receive_command.empty() || !c.send_command.empty() ||
                          (n == 4 && !c.send_batch_command.empty());
    over_intern[n - 2] = c;
  }
}

void extrn_prots(const std::filesystem::path& datadir) {
  Protocols protocols(datadir);
  auto& externs = protocols.external();

  bool done = false;
  do {
    curses_out->Cls(ACS_CKBOARD);
    std::vector<ListBoxItem> items;
    items.emplace_back("2. XModem (Internal)", 0, 2);
    items.emplace_back("X. XModem CRC (Internal)", 0, 3);
    items.emplace_back("Y. YModem (Internal)", 0, 4);
    for (auto i = 0; i < wwiv::stl::ssize(externs); i++) {
      items.emplace_back(fmt::format("{}. {} (External)", i + 6, prot_name(externs, i+6)), 0, i+6);
    }
    CursesWindow* window(curses_out->window());
    ListBox list(window, "Select Protocol", items);

    list.selection_returns_hotkey(true);
    list.set_additional_hotkeys("DI");
    list.set_help_items({{"Esc", "Exit"}, {"Enter", "Edit"}, {"D", "Delete"}, {"I", "Insert"} });
    auto result = list.Run();
    const auto max_protocol_number = size_int(externs) -1 + 6;

    if (result.type == ListBoxResultType::HOTKEY) {
      switch (result.hotkey) {
      case 'D': {
        if (!externs.empty()) {
          if (items[result.selected].data() < 6) {
            messagebox(curses_out->window(), "You can only delete external protocols.");
            break;
          }
          auto prompt = fmt::format("Delete '{}' ?", items[result.selected].text());
          auto yn = dialog_yn(window, prompt);
          if (!yn) {
            break;
          }
          auto pos = result.selected - 3; // 3 is the number of internal protocols listed.
          erase_at(externs, pos);
        }
      } break;
      case 'I': {
        if (externs.size() >= Protocols::kMaxLegacyExternal) {
          messagebox(curses_out->window(), "Too many external protocols.");
          break;
        }
        auto prompt = fmt::format("Insert before which (6-{}) ? ", max_protocol_number + 1);
        auto pos = dialog_input_number(curses_out->window(), prompt, 2, max_protocol_number + 1);
        if (pos >= 6 && pos <= wwiv::stl::ssize(externs) + 6) {
          size_t extern_pos = pos - 6;
          if (extern_pos > externs.size()) {
            externs.push_back({});
          } else {
            insert_at(externs, extern_pos, protocol_t{});
          }
          edit_prot(protocols, pos);
        } else {
          messagebox(curses_out->window(), fmt::format("Invalid entry: {}", pos));
        }
      } break;
      }
    } else if (result.type == ListBoxResultType::SELECTION) {
      edit_prot(protocols, items[result.selected].data());
    } else if (result.type == ListBoxResultType::NO_SELECTION) {
      done = true;
    }
  } while (!done);

  if (!protocols.Save()) {
    messagebox(curses_out->window(), "Unable to save the protocols.");
  }
}
