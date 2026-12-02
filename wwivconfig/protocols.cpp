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
using wwiv::sdk::protocol_driver_t;
using wwiv::sdk::protocol_t;
using wwiv::sdk::Protocols;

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

// The form for an external program: protocols 7 and up, or a fixed slot
// set to one. fixed_name names a fixed slot, whose description can't change.
static void edit_external(protocol_t& c, const std::string& fixed_name) {
  auto y = 1;
  EditItems items{};
  if (!fixed_name.empty()) {
    items.add(new Label("Protocol:"), 1, y);
    items.add(new Label(fixed_name + " (external program)"), 2, y++)->set_right_justified(false);
  } else {
    items.add(new Label("Description:"), 1, y);
    items.add(new StringEditItem<std::string&>(45, c.description, EditLineMode::ALL), 2, y++);
  }
  items.add(new Label("Xfer OK code:"), new NumberEditItem<uint16_t>(&c.ok_exit_code), 1, y++);
  items.add(new Label("Error correcting:"), new BooleanEditItem(&c.error_correcting),
            "The protocol checks for errors itself. Kept for older tools; WWIV doesn't use it.",
            1, y++);
  items.add(new Label("BiModem:"), new BooleanEditItem(&c.bimodem),
            "Sends and receives at once. Kept for older tools; WWIV doesn't use it.", 1, y++);
  items.add(new Label("Exec mode:"),
            new ToggleEditItem<chain_exec_mode_t>(exec_modes(c.exec_mode), &c.exec_mode),
            "How the program reaches the caller. Socket modes pass the socket as %Z and "
            "always run in binary.",
            1, y++);
  const auto add_command = [&](const char* label, std::string& cmd) {
    items.add(new Label(label), 1, y);
    items.add(new Label(""), 2, y++); // hack to fix layout
    items.add(new StringEditItem<std::string&>(70, cmd, EDITLINE_FILENAME_CASE), 1, y++);
  };
  add_command("Receive command line:", c.receive_command);
  add_command("Send command line:", c.send_command);
  add_command("Receive batch command line:", c.receive_batch_command);
  add_command("Send batch command line:", c.send_batch_command);
  ++y;
  items.add(new MultilineLabel(R""""(%1 = com port baud rate
%2 = port number
%3 = filename to transfer, filename list to send for batch
%4 = modem speed
%5 = filename list to receive for batch UL
%Z = socket (port or path) for the socket exec modes
An empty command line isn't offered. Batch protocols >MUST< support DSZLOG.)""""),
            1, y);
  items.relayout_items_and_labels();
  items.Run("Protocol Configuration");
}

// Edits the protocol at position index in the list.
static void edit_prot(Protocols& protocols, int index) {
  auto& list = protocols.protocols();
  auto c = list.at(index);
  if (index >= Protocols::kNumFixed) {
    edit_external(c, "");
    list.at(index) = c;
    return;
  }

  // A fixed slot (ASCII ... Zmodem) keeps its number: it's that built-in
  // protocol, which has nothing to set, or an external program used in
  // its place. Ask which first.
  const auto builtin = Protocols::builtin(index);
  const auto name = fmt::format("{}. {}", Protocols::number_of(index), builtin.description);
  std::vector<ListBoxItem> choices{{"Built-in", 0, 0}, {"External program...", 0, 1}};
  ListBox choose(curses_out->window(), name, choices);
  choose.set_selected(c.external ? 1 : 0);
  choose.set_help_items({{"Esc", "Cancel"}, {"Enter", "Select"}});
  const auto result = choose.Run();
  if (result.type != ListBoxResultType::SELECTION) {
    return;
  }
  if (choices[result.selected].data() == 0) {
    // Keep the program's settings, unused, in case it's switched back.
    c.external = false;
  } else {
    c.external = true;
    edit_external(c, name);
  }
  c.description = builtin.description;
  list.at(index) = c;
}

void extrn_prots(const std::filesystem::path& datadir) {
  Protocols protocols(datadir);
  if (!protocols.IsInitialized()) {
    // Editing would mean saving over it with whatever could be salvaged.
    messagebox(curses_out->window(),
               {"data/protocols.json can't be read (see the log for why).",
                "Fix or remove it, then try again. Until then the BBS",
                "uses nextern.dat and nintern.dat."});
    return;
  }
  auto& list = protocols.protocols();

  bool done = false;
  // Stay on the protocol just edited when the list comes back.
  auto selected = 0;
  do {
    curses_out->Cls(ACS_CKBOARD);
    std::vector<ListBoxItem> items;
    for (auto i = 0; i < wwiv::stl::ssize(list); i++) {
      const auto& p = list[i];
      const auto kind =
          wwiv::sdk::active_driver(p) == protocol_driver_t::none ? "External" : "Built-in";
      items.emplace_back(fmt::format("{}. {} ({})", Protocols::number_of(i), p.description, kind),
                         0, i);
    }
    CursesWindow* window(curses_out->window());
    ListBox list_box(window, "Select Protocol", items);
    list_box.set_selected(std::min<int>(selected, size_int(items) - 1));

    list_box.selection_returns_hotkey(true);
    list_box.set_additional_hotkeys("DI");
    list_box.set_help_items({{"Esc", "Exit"}, {"Enter", "Edit"}, {"D", "Delete"}, {"I", "Insert"} });
    auto result = list_box.Run();
    selected = result.selected;
    const auto num_external = ssize(list) - Protocols::kNumFixed;

    if (result.type == ListBoxResultType::HOTKEY) {
      switch (result.hotkey) {
      case 'D': {
        const auto index = items[result.selected].data();
        if (index < Protocols::kNumFixed) {
          messagebox(window, "The built-in protocols can't be deleted; set them to "
                             "an external program instead.");
          break;
        }
        if (!dialog_yn(window, fmt::format("Delete '{}' ?", items[result.selected].text()))) {
          break;
        }
        erase_at(list, index);
      } break;
      case 'I': {
        if (num_external >= Protocols::kMaxLegacyExternal) {
          messagebox(window, "Too many external protocols.");
          break;
        }
        const auto first = Protocols::kFirstExternal;
        const auto last = Protocols::number_of(ssize(list));
        const auto prompt = fmt::format("Insert before which ({}-{}) ? ", first, last);
        const auto num = dialog_input_number(window, prompt, first, last);
        if (num < first || num > last) {
          messagebox(window, fmt::format("Invalid entry: {}", num));
          break;
        }
        // Numbers from kFirstExternal are positions kNumFixed and up.
        const auto index = num - first + Protocols::kNumFixed;
        insert_at(list, index, protocol_t{.description = "New protocol"});
        edit_prot(protocols, index);
      } break;
      }
    } else if (result.type == ListBoxResultType::SELECTION) {
      edit_prot(protocols, items[result.selected].data());
    } else if (result.type == ListBoxResultType::NO_SELECTION) {
      done = true;
    }
  } while (!done);

  // protocols.json, and nextern.dat and nintern.dat rebuilt from it.
  if (!protocols.Save()) {
    messagebox(curses_out->window(), "Unable to save the protocols.");
  }
}
