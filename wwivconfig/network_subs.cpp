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

#include "wwivconfig/network_subs.h"

#include "common/value/bbsvalueprovider.h"
#include "common/value/uservalueprovider.h"
#include "core/file.h"
#include "core/jsonfile.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "local_io/null_local_io.h"
#include "localui/curses_win.h"
#include "localui/edit_items.h"
#include "localui/input.h"
#include "localui/listbox.h"
#include "localui/wwiv_curses.h"
#include "sdk/acs/acs.h"
#include "sdk/conf/conf.h"
#include "sdk/conf/conf_cereal.h"
#include "sdk/net/sub_subscribe.h"
#include "sdk/net/subs_lst.h"
#include "sdk/usermanager.h"

#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <streambuf>
#include <string>
#include <utility>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::local::ui;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::strings;

namespace {

std::string clean(std::string s) {
  for (auto& c : s) {
    if (static_cast<unsigned char>(c) < ' ') {
      c = ' ';
    }
  }
  return s;
}

void show(CursesWindow* window, const std::vector<std::string>& lines) {
  const auto width = static_cast<size_t>(std::max(20, curses_out->window()->GetMaxX() - 8));
  std::vector<std::string> wrapped;
  for (const auto& raw : lines) {
    auto line = clean(raw);
    while (line.size() > width) {
      auto cut = line.rfind(' ', width);
      if (cut == std::string::npos || cut == 0) {
        cut = width;
      }
      wrapped.push_back(line.substr(0, cut));
      line.erase(0, cut);
      while (!line.empty() && line.front() == ' ') {
        line.erase(line.begin());
      }
    }
    wrapped.push_back(line);
  }
  const auto page = static_cast<size_t>(std::max(5, curses_out->window()->GetMaxY() - 8));
  for (size_t i = 0; i < wrapped.size(); i += page) {
    const auto end = std::min(wrapped.size(), i + page);
    messagebox(window,
               std::vector<std::string>(wrapped.begin() + static_cast<std::ptrdiff_t>(i),
                                        wrapped.begin() + static_cast<std::ptrdiff_t>(end)));
  }
}

std::string join(const std::vector<std::string>& v) {
  std::string s;
  for (const auto& x : v) {
    if (!s.empty()) {
      s += ", ";
    }
    s += x;
  }
  return s;
}

// Temporarily discards console log output while saving. File logging is unchanged.
class ScopedConsoleLogSilence final {
public:
  ScopedConsoleLogSilence() : old_(std::cerr.rdbuf(&null_)) {}
  ~ScopedConsoleLogSilence() { std::cerr.rdbuf(old_); }
  ScopedConsoleLogSilence(const ScopedConsoleLogSilence&) = delete;
  ScopedConsoleLogSilence& operator=(const ScopedConsoleLogSilence&) = delete;

private:
  class NullBuffer final : public std::streambuf {
  protected:
    int_type overflow(int_type c) override { return traits_type::not_eof(c); }
  };
  NullBuffer null_;
  std::streambuf* old_;
};

class ConferencePickerItem final : public SubDialog<std::string> {
public:
  ConferencePickerItem(const Config& config, std::string& value,
                       const std::set<conference_t>& confs)
      : SubDialog<std::string>(config, value), value_(value), confs_(confs) {
    set_width(50);
  }

  void RunSubDialog(CursesWindow* window) override {
    auto pending = ToStringUpperCase(value_);
    std::vector<std::pair<char, std::string>> choices;
    for (const auto& c : confs_) {
      choices.emplace_back(to_upper_case_char(c.key.key()), clean(c.conf_name));
    }
    // Keep unknown keys visible so the sysop can unmark them.
    for (const auto c : unknown_subscribe_conferences(pending, confs_)) {
      if (std::none_of(choices.begin(), choices.end(),
                       [c](const auto& choice) { return choice.first == c; })) {
        choices.emplace_back(c, "(Unknown conference)");
      }
    }
    if (choices.empty()) {
      messagebox(window, "No message conferences are configured on this board.");
      return;
    }

    std::string hotkeys = " ";
    for (const auto& [key, name] : choices) {
      if (is_conference_hotkey(key)) {
        hotkeys.push_back(key);
      }
    }

    int current = 0;
    bool changed = false;
    while (true) {
      std::vector<ListBoxItem> items;
      for (size_t i = 0; i < choices.size(); ++i) {
        const auto& [key, name] = choices[i];
        const auto* mark = pending.find(key) != std::string::npos ? "[X]" : "[ ]";
        auto text = clean(fmt::format("{} {}) {}", mark, key, name));
        // Keep the width stable while toggling.
        text.resize(68, ' ');
        items.emplace_back(std::move(text), is_conference_hotkey(key) ? key : 0,
                           static_cast<int>(i));
      }
      ListBox box(window, "Conferences: Enter saves, Esc cancels", items);
      box.set_additional_hotkeys(hotkeys);
      box.set_help_items(
          {{"Esc", "Cancel"}, {"Spc", "Toggle"}, {"A-Z", "Toggle key"}, {"Enter", "Done"}});
      box.set_context_help("Conference keys toggle that conference, as in the //BE sub editor.");
      box.set_selected(current);
      const auto result = box.Run();
      if (result.type == ListBoxResultType::NO_SELECTION) {
        return;
      }
      if (result.type == ListBoxResultType::SELECTION) {
        if (changed) {
          value_ = pending;
        }
        return;
      }
      if (result.selected < 0 || static_cast<size_t>(result.selected) >= choices.size()) {
        continue;
      }
      current = result.selected;
      const auto key = choices[static_cast<size_t>(current)].first;
      if ((result.hotkey == ' ' || result.hotkey == key) && key != 0) {
        pending = toggle_subscribe_conference(pending, key);
        changed = true;
      }
    }
  }

protected:
  [[nodiscard]] std::string menu_label() const override {
    std::string label;
    if (confs_.empty() && value_.empty()) {
      label = "(No conferences defined)";
    } else {
      label = (value_.empty() ? std::string("(None)") : value_) + " [Enter to choose]";
    }
    const auto w = static_cast<size_t>(std::max(0, width()));
    label.resize(w, ' ');
    return label;
  }

private:
  static bool is_conference_hotkey(char key) {
    return (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9');
  }

  std::string& value_;
  const std::set<conference_t>& confs_;
};

class SubsBrowser final {
public:
  SubsBrowser(CursesWindow* window, const Config& config, Networks& networks, int net_num)
      : window_(window), config_(config), networks_(networks), net_num_(net_num),
        net_(networks.at(net_num)), subs_(config.datadir(), networks.networks()) {
    net_.dir = File::absolute(config.root_directory(), net_.dir);
  }

  void Run() {
    if (net_.type != network_type_t::wwivnet) {
      messagebox(window_, "subs.lst is only available for WWIVnet networks.");
      return;
    }
    if (net_.sysnum == 0) {
      messagebox(window_, "Set the WWIVnet node number before browsing subs.lst.");
      return;
    }
    list_ = load_subs_lst(net_.dir);
    if (!list_.found) {
      show(window_, {"Unable to find subs.lst in", net_.dir.string()});
      return;
    }
    hosts_ = load_subscribe_hosts(net_);
    if (!reload()) {
      return;
    }
    conference_file_t confs{};
    JsonFile f(FilePath(config_.datadir(), "conference.json"), "conf", confs, 1);
    if (f.Load()) {
      confs_ = std::move(confs.subs);
    }
    if (confs_.size() == 1) {
      settings_.conf = std::string(1, to_upper_case_char(confs_.begin()->key.key()));
    }

    int current = -1;
    while (true) {
      std::vector<int> visible;
      std::vector<ListBoxItem> items;
      const auto width = std::max(40, curses_out->window()->GetMaxX() * 9 / 10);
      for (size_t i = 0; i < list_.entries.size(); ++i) {
        const auto& e = list_.entries[i];
        const auto status = get_subscribe_status(subs_, net_, net_num_, hosts_, e);
        if (!matches(e, status)) {
          continue;
        }
        const auto index = static_cast<int>(i);
        visible.push_back(index);
        const auto* mark = "[ ]";
        std::string state;
        switch (status) {
        case subscribe_status_t::available:
          mark = find_selection(e) >= 0 ? "[X]" : "[ ]";
          state = (e.options & OPTION_AUTO) ? "auto" : "manual";
          break;
        case subscribe_status_t::carried:
          mark = "[-]";
          state = "carried";
          if (find_stale(e.stype) != nullptr) {
            mark = "[!]";
            state = "stale";
          }
          break;
        case subscribe_status_t::local:
          mark = "[-]";
          state = "local";
          break;
        case subscribe_status_t::unknown_host:
          mark = "[-]";
          state = "unknown";
          break;
        case subscribe_status_t::invalid:
          mark = "[-]";
          state = "invalid";
          break;
        }
        const auto sel = find_selection(e);
        const auto& description = sel >= 0 && !selected_[static_cast<size_t>(sel)].name.empty()
                                      ? selected_[static_cast<size_t>(sel)].name
                                      : e.description;
        auto text = fmt::format("{} {:<7.7} {:<6} {:<5} {:<7} {}", mark, clean(e.stype),
                                fmt::format("@{}", e.host), subs_lst_flags(e.options), state,
                                clean(description));
        if (text.size() < static_cast<size_t>(width)) {
          text.resize(static_cast<size_t>(width), ' ');
        }
        items.emplace_back(std::move(text), 0, index);
      }
      if (items.empty()) {
        items.emplace_back("No matching subs. Press / or F to search, C to change category.", 0,
                           -1);
      }

      auto title = fmt::format("{} subs.lst: {} shown, {} selected", net_.name, visible.size(),
                               selected_.size());
      if (!stale_.empty()) {
        title += fmt::format(", {} stale", stale_.size());
      }
      if (!search_.empty()) {
        title += fmt::format(" [{}]", search_);
      }
      if (category_) {
        title += fmt::format(" {{{}}}", category_name(*category_));
      }
      const auto max_title = static_cast<size_t>(width - 4);
      if (title.size() > max_title) {
        title.resize(max_title);
      }

      ListBox box(window_, clean(title), items);
      box.set_additional_hotkeys("/FCH MEAO?");
      box.set_help_items({{"Esc", "Exit"},
                          {"/ F", "Find"},
                          {"C", "Cat"},
                          {"H", hide_carried_ ? "Show" : "Hide"},
                          {"Spc", "Mark"},
                          {"M", "All"},
                          {"Enter", "Info"},
                          {"E", "Edit"},
                          {"A", "Add"},
                          {"O", "Stale"},
                          {"?", "Help"}});
      const auto pos = std::find(visible.begin(), visible.end(), current);
      box.set_selected(pos == visible.end() ? 0 : static_cast<int>(pos - visible.begin()));
      box.set_context_help(
          "Mark subs that need the same settings; one set of settings applies to all.");
      const auto result = box.Run();

      int index = -1;
      if (result.type != ListBoxResultType::NO_SELECTION && result.selected >= 0 &&
          static_cast<size_t>(result.selected) < visible.size()) {
        index = visible[static_cast<size_t>(result.selected)];
        current = index;
      }

      if (result.type == ListBoxResultType::NO_SELECTION) {
        if (selected_.empty() ||
            dialog_yn(window_,
                      fmt::format("Discard {} selected sub(s) and exit?", selected_.size()))) {
          return;
        }
        continue;
      }
      if (result.type == ListBoxResultType::SELECTION) {
        if (index >= 0) {
          details(list_.entries[static_cast<size_t>(index)]);
        }
        continue;
      }
      switch (result.hotkey) {
      case '/':
      case 'F': {
        auto s = dialog_input_string(window_, "Search (blank clears): ", 40);
        search_ = StringTrim(std::string_view(s));
        current = -1;
        break;
      }
      case 'C':
        choose_category();
        current = -1;
        break;
      case 'H':
        hide_carried_ = !hide_carried_;
        break;
      case ' ':
        if (index >= 0) {
          toggle(list_.entries[static_cast<size_t>(index)]);
        }
        break;
      case 'M':
        mark_visible(visible);
        break;
      case 'E':
        if (index >= 0) {
          edit(list_.entries[static_cast<size_t>(index)]);
        }
        break;
      case 'A':
        review();
        break;
      case 'O':
        show_stale();
        break;
      case '?':
        show(window_, {"A: All selected subs share Read ACS, Post ACS, Max Messages,",
                       "Conferences, Send Requests, Email Other Hosts, and ANSI Only settings.",
                       "Mark subs sharing the same settings together; add others separately.",
                       "In Conferences, press Enter to choose from the configured conferences.", "",
                       "/ or F: Search (enter a blank search to clear it)", "C: Filter by category",
                       "H: Hide or show subs this board already carries",
                       "Space: Select or unselect the current sub",
                       "M: Select or unselect all visible available subs", "Enter: Show details",
                       "E: Edit the name and filename of a pending sub",
                       "A: Review and add the selected subs",
                       "O: List stale networked subs on this board", "Esc: Exit", "",
                       "auto: The host accepts automated requests.",
                       "manual: Contact the host sysop to request the sub.",
                       "[!] stale: This board carries the sub, but its subtype is missing from",
                       "subs.lst, subs.lst lists a different host, or its host is not in",
                       "bbsdata.net. Press O for the reasons. Remove or relink stale subs",
                       "with //BE in the BBS."});
        break;
      default:
        break;
      }
    }
  }

private:
  bool reload() {
    if (!load_subs_for_subscribe(config_, subs_)) {
      messagebox(window_, "Unable to read the existing subs.");
      return false;
    }
    stale_ = find_stale_subs(subs_, net_, net_num_, list_, hosts_);
    return true;
  }

  const stale_sub_t* find_stale(const std::string& stype) const {
    for (const auto& stale : stale_) {
      if (iequals(stale.stype, stype)) {
        return &stale;
      }
    }
    return nullptr;
  }

  void show_stale() {
    if (!reload()) {
      return;
    }
    std::vector<std::string> lines;
    if (stale_.empty()) {
      lines.emplace_back(fmt::format("No stale networked subs were found for {}.", net_.name));
    } else {
      lines.emplace_back(fmt::format("Stale networked subs on {} ({}):", net_.name, stale_.size()));
      lines.emplace_back("");
      for (const auto& stale : stale_) {
        lines.emplace_back(fmt::format("{}  {} ({})  host @{}", stale.stype, stale.name,
                                       stale.filename, stale.host));
        for (const auto reason : stale.reasons) {
          lines.emplace_back(fmt::format("  {}", stale_sub_reason_text(stale, reason)));
        }
      }
      lines.emplace_back("");
      lines.emplace_back("Remove or relink these subs with //BE (//BOARDEDIT) in the BBS.");
      lines.emplace_back("This check does not change any subs.");
    }
    if (!list_.found || list_.entries.empty()) {
      lines.emplace_back("");
      lines.emplace_back(
          "subs.lst is missing or empty, so subtypes and listed hosts were not checked.");
    }
    if (hosts_.empty()) {
      lines.emplace_back("");
      lines.emplace_back("bbsdata.net is missing or empty, so host nodes were not checked.");
    }
    show(window_, lines);
  }

  std::string category_name(int16_t c) const {
    const auto it = list_.categories.find(c);
    if (it != list_.categories.end()) {
      return it->second;
    }
    return c == 0 ? "Uncategorized Subs" : fmt::format("Category {}", c);
  }

  std::string host_name(int16_t host) const {
    if (host > 0) {
      const auto it = hosts_.find(static_cast<uint16_t>(host));
      if (it != hosts_.end()) {
        return fmt::format("@{} {}", host, it->second);
      }
    }
    return fmt::format("@{} (unknown)", host);
  }

  int find_selection(const subs_lst_entry_t& e) const {
    for (size_t i = 0; i < selected_.size(); ++i) {
      if (iequals(selected_[i].entry.stype, e.stype)) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }

  bool matches(const subs_lst_entry_t& e, subscribe_status_t status) const {
    if (hide_carried_ && status == subscribe_status_t::carried) {
      return false;
    }
    if (category_ && e.category != *category_) {
      return false;
    }
    if (search_.empty()) {
      return true;
    }
    const auto haystack =
        ToStringUpperCase(fmt::format("{} {} {} {} {}", e.stype, e.description, host_name(e.host),
                                      subs_lst_flags(e.options), category_name(e.category)));
    std::istringstream words(ToStringUpperCase(search_));
    std::string word;
    while (words >> word) {
      if (haystack.find(word) == std::string::npos) {
        return false;
      }
    }
    return true;
  }

  std::string status_text(const subs_lst_entry_t& e) const {
    switch (get_subscribe_status(subs_, net_, net_num_, hosts_, e)) {
    case subscribe_status_t::available:
      return "Available";
    case subscribe_status_t::carried: {
      const auto n = find_subscribed_sub(subs_, net_num_, e.stype);
      if (n >= 0) {
        const auto& s = subs_.sub(static_cast<size_t>(n));
        auto text = fmt::format("Already carried as {} ({})", s.name, s.filename);
        if (const auto* stale = find_stale(e.stype)) {
          text += ". Stale:";
          for (const auto reason : stale->reasons) {
            text += " " + stale_sub_reason_text(*stale, reason) + ";";
          }
          text += " remove or relink it with //BE in the BBS";
        }
        return text;
      }
      return "Already carried";
    }
    case subscribe_status_t::local:
      return "Hosted by this board";
    case subscribe_status_t::unknown_host:
      return "Host is not listed in bbsdata.net";
    case subscribe_status_t::invalid:
      return "Invalid sub type";
    }
    return {};
  }

  void details(const subs_lst_entry_t& e) {
    std::vector<std::string> lines{fmt::format("Sub type: {}", e.stype),
                                   fmt::format("Description: {}", e.description),
                                   fmt::format("Host: {}", host_name(e.host)),
                                   fmt::format("Category: {}", category_name(e.category)),
                                   fmt::format("Status: {}", status_text(e))};
    if (e.options & OPTION_AUTO) {
      lines.emplace_back("R: Accepts automated add and drop requests");
    } else {
      lines.emplace_back("No R flag: Ask the host sysop to add this board");
    }
    if (e.options & OPTION_NO_TAG) {
      lines.emplace_back("T: Tag lines are not allowed");
    }
    if (e.options & OPTION_GATED) {
      lines.emplace_back("G: Gated to another network");
    }
    if (e.options & OPTION_NETVAL) {
      lines.emplace_back("N: Network validation");
    }
    if (e.options & OPTION_ANSI) {
      lines.emplace_back("A: ANSI");
    }
    const auto sel = find_selection(e);
    if (sel >= 0) {
      const auto plan =
          plan_subscriptions(config_, subs_, net_, net_num_, hosts_, selected_, settings_);
      for (size_t i = 0; i < plan.selections.size(); ++i) {
        if (plan.selections[i] == static_cast<size_t>(sel)) {
          lines.emplace_back(fmt::format("Pending name: {}", plan.subs[i].name));
          lines.emplace_back(fmt::format("Pending filename: {}", plan.subs[i].filename));
        }
      }
    }
    show(window_, lines);
  }

  void choose_category() {
    std::map<int16_t, int> counts;
    for (const auto& e : list_.entries) {
      ++counts[e.category];
    }
    std::vector<std::optional<int16_t>> choices{std::nullopt};
    std::vector<ListBoxItem> items{
        ListBoxItem(fmt::format("All categories ({})", list_.entries.size()))};
    int selected = 0;
    for (const auto& [c, count] : counts) {
      if (category_ && *category_ == c) {
        selected = static_cast<int>(choices.size());
      }
      choices.emplace_back(c);
      items.emplace_back(clean(fmt::format("{}. {} ({})", c, category_name(c), count)));
    }
    ListBox box(window_, "Select Category", items);
    box.set_selected(selected);
    const auto result = box.Run();
    if (result.type == ListBoxResultType::SELECTION && result.selected >= 0 &&
        static_cast<size_t>(result.selected) < choices.size()) {
      category_ = choices[static_cast<size_t>(result.selected)];
    }
  }

  void toggle(const subs_lst_entry_t& e) {
    const auto sel = find_selection(e);
    if (sel >= 0) {
      selected_.erase(selected_.begin() + sel);
      return;
    }
    if (get_subscribe_status(subs_, net_, net_num_, hosts_, e) != subscribe_status_t::available) {
      show(window_, {fmt::format("{} cannot be added: {}", e.stype, status_text(e))});
      return;
    }
    selected_.push_back(subscribe_selection_t{e, {}, {}});
  }

  void mark_visible(const std::vector<int>& visible) {
    std::vector<const subs_lst_entry_t*> eligible;
    bool all = true;
    for (const auto i : visible) {
      const auto& e = list_.entries[static_cast<size_t>(i)];
      if (get_subscribe_status(subs_, net_, net_num_, hosts_, e) == subscribe_status_t::available) {
        eligible.push_back(&e);
        if (find_selection(e) < 0) {
          all = false;
        }
      }
    }
    for (const auto* e : eligible) {
      const auto sel = find_selection(*e);
      if (all && sel >= 0) {
        selected_.erase(selected_.begin() + sel);
      } else if (!all && sel < 0) {
        selected_.push_back(subscribe_selection_t{*e, {}, {}});
      }
    }
  }

  void edit(const subs_lst_entry_t& e) {
    if (!reload()) {
      return;
    }
    if (get_subscribe_status(subs_, net_, net_num_, hosts_, e) != subscribe_status_t::available) {
      show(window_, {fmt::format("{} cannot be added: {}", e.stype, status_text(e))});
      return;
    }
    if (find_selection(e) < 0) {
      selected_.push_back(subscribe_selection_t{e, {}, {}});
    }
    const auto sel = static_cast<size_t>(find_selection(e));
    const auto defaults = make_network_sub(e, net_num_, settings_);
    auto name = selected_[sel].name.empty() ? defaults.name : selected_[sel].name;
    std::string filename = selected_[sel].filename;
    if (filename.empty()) {
      const auto plan =
          plan_subscriptions(config_, subs_, net_, net_num_, hosts_, selected_, settings_);
      for (size_t i = 0; i < plan.selections.size(); ++i) {
        if (plan.selections[i] == sel) {
          filename = plan.subs[i].filename;
        }
      }
      if (filename.empty()) {
        filename = unique_sub_filename(config_, subs_, e.stype);
      }
    }
    const auto original_filename = filename;

    while (true) {
      EditItems items{};
      items.add(new Label("Name:"), new StringEditItem<std::string&>(40, name, EditLineMode::ALL),
                "Name of the new sub (up to 40 characters)", 1, 1);
      items.add(new Label("Filename:"),
                new StringEditItem<std::string&>(8, filename, EditLineMode::ALL),
                "Base filename for messages, up to 8 letters, digits, _ or -", 1, 2);
      items.relayout_items_and_labels();
      items.Run(fmt::format("Edit pending sub {}", e.stype));

      StringTrim(&name);
      StringTrim(&filename);
      filename = ToStringLowerCase(filename);
      if (name.empty()) {
        messagebox(window_, "Enter a name for the sub.");
        continue;
      }
      if (!valid_sub_filename(filename)) {
        messagebox(window_, "Invalid filename. Use 1 to 8 letters, digits, _ or -.");
        continue;
      }
      if (sub_filename_in_use(config_, subs_, filename)) {
        show(window_,
             {fmt::format("Filename '{}' is already used by a sub or message files.", filename)});
        continue;
      }
      bool duplicate = false;
      for (size_t i = 0; i < selected_.size(); ++i) {
        if (i != sel && iequals(selected_[i].filename, filename)) {
          duplicate = true;
        }
      }
      if (duplicate) {
        show(window_, {fmt::format("Another selected sub uses the filename '{}'.", filename)});
        continue;
      }
      break;
    }
    selected_[sel].name = name == defaults.name ? std::string() : name;
    if (filename != original_filename || !selected_[sel].filename.empty()) {
      selected_[sel].filename = filename;
    }
  }

  void review() {
    if (selected_.empty()) {
      messagebox(window_, "No subs are selected. Press Space or M to select subs.");
      return;
    }
    if (!reload()) {
      return;
    }
    hosts_ = load_subscribe_hosts(net_);
    stale_ = find_stale_subs(subs_, net_, net_num_, list_, hosts_);

    const UserManager um(config_);
    User user{};
    if (!um.readuser(&user, 1)) {
      user.set_name("SYSOP");
      user.sl(255);
      user.dsl(255);
    }
    wwiv::common::value::UserValueProvider up(config_, user, 255, config_.sl(255));
    wwiv::local::io::NullLocalIO null_io;
    const wwiv::common::SessionContext sess(&null_io);
    wwiv::common::value::BbsValueProvider bbs_provider(config_, sess);
    std::vector<const value::ValueProvider*> providers{&up, &bbs_provider};

    std::string conf_help = "Conference keys for the new subs.";
    for (const auto& c : confs_) {
      conf_help += fmt::format(" {}={}", c.key.key(), c.conf_name);
    }

    while (true) {
      auto settings = settings_;
      {
        EditItems items{};
        int y = 1;
        items.add(new Label("Read ACS:"),
                  new ACSEditItem(config_, providers, 50, settings.read_acs),
                  "ACS required to read the new subs", 1, y++);
        items.add(new Label("Post ACS:"),
                  new ACSEditItem(config_, providers, 50, settings.post_acs),
                  "ACS required to post on the new subs", 1, y++);
        items.add(new Label("Max Messages:"),
                  new NumberEditItem<uint16_t, 5>(&settings.maxmsgs, 1, 65535),
                  "Maximum number of messages to keep in each new sub", 1, y++);
        items.add(
            new Label("Conferences:"), new ConferencePickerItem(config_, settings.conf, confs_),
            "Press Enter to choose conferences from the list of configured conferences", 1, y++);
        items.add(new Label("Send Requests:"), new BooleanEditItem(&settings.send_requests),
                  "Queue add requests to hosts that accept automated requests (R)", 1, y++);
        items.add(new Label("Email Other Hosts:"), new BooleanEditItem(&settings.email_manual),
                  "Email the host sysop for subs that don't accept automated requests", 1, y++);
        items.add(new Label("ANSI Only:"), new BooleanEditItem(&settings.apply_ansi),
                  "Make subs flagged A in subs.lst ANSI only", 1, y++);
        items.relayout_items_and_labels();
        items.Run(selected_.size() == 1
                      ? std::string("Settings apply to 1 selected sub")
                      : fmt::format("Settings apply to all {} selected subs", selected_.size()));
      }

      bool valid = true;
      StringTrim(&settings.read_acs);
      StringTrim(&settings.post_acs);
      for (const auto* acs : {&settings.read_acs, &settings.post_acs}) {
        const auto [ok, error, info] = acs::validate_acs(*acs, providers);
        if (acs->empty() || !ok) {
          show(window_, {fmt::format("Invalid ACS '{}': {}", *acs, error)});
          valid = false;
        }
      }
      if (settings.maxmsgs == 0) {
        messagebox(window_, "Maximum messages must be at least 1.");
        valid = false;
      }
      settings.conf = ToStringUpperCase(settings.conf);
      const auto unknown = unknown_subscribe_conferences(settings.conf, confs_);
      if (!unknown.empty()) {
        show(window_, {fmt::format("Unknown conference key(s): {}", unknown), conf_help});
        valid = false;
      }
      if (!valid) {
        settings_ = settings;
        if (dialog_yn(window_, "Correct the settings?")) {
          continue;
        }
        return;
      }
      settings_ = settings;

      if (!reload()) {
        return;
      }
      const auto plan =
          plan_subscriptions(config_, subs_, net_, net_num_, hosts_, selected_, settings_);
      if (!plan.error.empty()) {
        show(window_, {plan.error});
        return;
      }
      if (!plan.skipped.empty()) {
        show(window_, {fmt::format("These subs are no longer available and will be skipped: {}",
                                   join(plan.skipped))});
      }
      if (plan.subs.empty()) {
        selected_.clear();
        messagebox(window_, "There are no available subs to add.");
        return;
      }

      std::vector<ListBoxItem> preview;
      int automatic = 0;
      for (size_t i = 0; i < plan.subs.size(); ++i) {
        const auto& s = plan.subs[i];
        const auto& e = selected_[plan.selections[i]].entry;
        const bool automatic_sub = (e.options & OPTION_AUTO) != 0;
        if (automatic_sub) {
          ++automatic;
        }
        std::string request = "local only";
        if (settings_.send_requests) {
          request = automatic_sub ? "request" : (settings_.email_manual ? "email" : "manual");
        }
        preview.emplace_back(
            clean(fmt::format("{:<7} {:<8} {:<6} {:<10} {}", s.nets.front().stype, s.filename,
                              fmt::format("@{}", s.nets.front().host), request, s.name)));
      }
      ListBox box(window_, "Subs to add: Enter continues, Esc cancels", preview);
      box.set_help_items({{"Esc", "Cancel"}, {"Enter", "Continue"}});
      if (box.Run().type != ListBoxResultType::SELECTION) {
        return;
      }

      if (!confs_.empty() && settings_.conf.empty()) {
        if (!dialog_yn(window_, std::vector<std::string>{
                                    "No conference is set for the new subs.",
                                    "Subs without a conference aren't shown in a conference.",
                                    "Continue without a conference?"})) {
          continue;
        }
      }

      const auto manual = static_cast<int>(plan.subs.size()) - automatic;
      std::vector<std::string> question{
          fmt::format("Add {} sub(s) to {}?", plan.subs.size(), net_.name)};
      if (settings_.send_requests) {
        question.push_back(fmt::format("Automated requests: {}", automatic));
        if (manual > 0) {
          question.push_back(settings_.email_manual
                                 ? fmt::format("Emails to host sysops: {}", manual)
                                 : fmt::format("Subs requiring a manual request: {}", manual));
        }
      } else {
        question.emplace_back("No requests will be sent.");
      }
      question.emplace_back("Press Y to add, or any other key to cancel");
      if (!dialog_yn(window_, question)) {
        return;
      }

      subscribe_result_t result;
      {
        // Keep packet logging on the log file from writing over the curses screen.
        const ScopedConsoleLogSilence silence;
        result =
            add_subscriptions(config_, networks_.networks(), net_num_, selected_, settings_, &plan);
      }
      reload();
      if (!result.saved) {
        show(window_, {result.error});
        return;
      }
      selected_.clear();
      std::vector<std::string> summary{
          fmt::format("Added {} sub(s).", result.added.size()),
          fmt::format("Queued {} automated request(s).", result.requests)};
      if (result.emails > 0) {
        summary.push_back(fmt::format("Queued {} email(s) to host sysops.", result.emails));
      }
      if (!result.manual.empty()) {
        summary.push_back(fmt::format("Ask the host sysop to add: {}", join(result.manual)));
      }
      if (!result.failed_requests.empty()) {
        summary.push_back(
            fmt::format("Unable to queue requests for: {}", join(result.failed_requests)));
      }
      for (const auto& w : result.warnings) {
        summary.push_back(w);
      }
      show(window_, summary);
      return;
    }
  }

  CursesWindow* window_;
  const Config& config_;
  Networks& networks_;
  int net_num_;
  Network net_;
  Subs subs_;
  subs_lst_t list_;
  subscribe_hosts_t hosts_;
  std::set<conference_t> confs_;
  std::vector<stale_sub_t> stale_;
  std::vector<subscribe_selection_t> selected_;
  subscribe_settings_t settings_;
  std::string search_;
  std::optional<int16_t> category_;
  bool hide_carried_{false};
};

} // namespace

void browse_network_subs(CursesWindow* window, const Config& config, Networks& networks,
                         int net_num) {
  SubsBrowser browser(window, config, networks, net_num);
  browser.Run();
}
