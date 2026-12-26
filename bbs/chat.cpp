/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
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

#include "bbs/chat.h"

#include "bbs/application.h"
#include "bbs/bbs.h"
#include "bbs/bbsutl.h"
#include "bbs/instmsg.h"
#include "bbs/multinst.h"
#include "common/input.h"
#include "common/output.h"
#include "common/pause.h"
#include "core/file.h"
#include "core/inifile.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "local_io/keycodes.h"
#include "sdk/filenames.h"
#include "sdk/instance.h"
#include "sdk/irc_bridge.h"
#include "sdk/names.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::local::io;
using namespace wwiv::sdk;
using namespace wwiv::strings;

namespace {

constexpr int NUM_CHANNELS = 10;

// A channel, and what a user needs to enter it.
struct ChatChannel {
  std::string name;
  int sl{0};
  // AR letter, or 0 for none.
  char ar{0};
  // M, F or A(ll)
  char sex{0};
  int min_age{0};
  int max_age{0};
};

// A word that sends text to the channel instead of being sent itself. Each %s
// in the text is replaced by the name of the user, then of the recipient.
struct ChatAction {
  bool needs_recipient{false};
  std::string word;
  std::string to_user;
  std::string to_recipient;
  std::string to_others;
  std::string singular;
};

struct ChatConfig {
  explicit ChatConfig(const IniFile& ini, int instance_number);

  // SL needed to enter secured channels and to skip the sex and age checks.
  int chatop_sl;
  bool prompt_for_channel;
  // What's sent before the text the user on this node types, to color it.
  std::string color;
  std::array<ChatChannel, NUM_CHANNELS> channels;
  std::vector<ChatAction> actions;
};

char first_char(const std::string& s) { return s.empty() ? '\0' : s.front(); }

ChatConfig::ChatConfig(const IniFile& ini, int instance_number)
    // No user has an SL of 256.
    : chatop_sl(ini.value<int>("CHATOP_SL", 256)), prompt_for_channel(ini.value<bool>("CH_PROMPT")),
      color(ini.value<std::string>(StrCat("C", instance_number))) {
  auto num = 0;
  for (auto& c : channels) {
    const auto key = StrCat("CH", ++num);
    c.name = ini.value<std::string>(StrCat(key, "A"));
    c.sl = ini.value<int>(StrCat(key, "B"));
    c.ar = first_char(ini.value<std::string>(StrCat(key, "C")));
    if (c.ar == '0') {
      c.ar = 0;
    }
    c.sex = first_char(ini.value<std::string>(StrCat(key, "D")));
    c.min_age = ini.value<int>(StrCat(key, "E"));
    c.max_age = ini.value<int>(StrCat(key, "F"));
  }

  const auto num_actions = ini.value<int>("NUM_ACTIONS");
  for (auto i = 1; i <= num_actions; i++) {
    ChatAction action;
    action.needs_recipient = ini.value<int>(StrCat(i, "A")) != 0;
    action.word = ini.value<std::string>(StrCat(i, "B"));
    action.to_user = ini.value<std::string>(StrCat(i, "C"));
    action.to_recipient = ini.value<std::string>(StrCat(i, "D"));
    action.to_others = ini.value<std::string>(StrCat(i, "E"));
    action.singular = ini.value<std::string>(StrCat(i, "F"));
    if (!action.word.empty()) {
      actions.push_back(std::move(action));
    }
  }
}

// Replaces each %s in text with the next one of names. The text comes from
// chat.ini, so it isn't used as a format string.
std::string expand_action(std::string_view text, const std::vector<std::string>& names) {
  std::string out;
  auto name = names.begin();
  for (;;) {
    const auto pos = text.find("%s");
    out += text.substr(0, pos);
    if (pos == std::string_view::npos) {
      return out;
    }
    if (name != names.end()) {
      out += *name++;
    }
    text.remove_prefix(pos + 2);
  }
}

// Splits off the first word, returning it and what follows it.
std::pair<std::string, std::string> split_word(const std::string& s) {
  auto [word, rest] = SplitOnce(StringTrim(s), " ");
  return {word, StringTrim(rest)};
}

// How many of the people on IRC to list.
constexpr size_t MAX_IRC_NICKS_SHOWN = 20;

// The longest name that fits in userrec.
constexpr size_t MAX_NAME_LEN = 30;

constexpr int channel_loc(int channel) { return channel + INST_LOC_CH1 - 1; }

struct OnlineUser {
  int node;
  std::string name;
};

// Who a line starting with / or > is for, and the text after the name.
struct Recipient {
  OnlineUser user;
  std::string text;
};

class ChatRoom {
public:
  ChatRoom(Application& app, Output& out, Input& in, ChatConfig config, irc_bridge_config_t irc)
      : app_(app), out_(out), in_(in), config_(std::move(config)), irc_(std::move(irc)) {}

  void Run();

private:
  // Handles a line the user typed. Returns false to leave the chatroom.
  bool HandleLine(const std::string& line);
  bool HandleAction(const std::string& line);

  bool EnterFirstChannel();
  void ChangeChannel();
  void EnterChannel(int channel);
  bool CanEnter(const ChatChannel& channel) const;
  void ListChannels() const;
  void ListActions() const;
  void ShowIntro() const;
  void ShowNames(const std::vector<std::string>& names) const;

  void Secure() const;
  void Unsecure() const;
  void RemoveUnusedLocks() const;
  std::filesystem::path LockFile(int channel) const;

  void Page() const;
  void Direct(const std::string& line) const;
  void Whisper(const std::string& line) const;
  void GenericAction(const std::string& text, bool possessive) const;
  void ExecuteAction(const ChatAction& action, const std::string& recipient) const;
  void ShowActionHelp(const ChatAction& action) const;
  void AnnounceMove(bool arriving) const;
  // Sends message to everyone else in this channel, except for skip_node.
  void SendToChannel(const std::string& message, int skip_node = 0) const;

  // Is this channel linked to IRC? The link may be down.
  bool OnIrc() const { return irc_.enabled && channel_ == irc_.chat_channel; }
  void ShowIrcNotice() const;
  void ShowIrcNicks() const;
  // Sends text to IRC, if this channel is linked to it and isn't secured.
  // prefix says who it's from.
  void SendToIrc(const std::string& prefix, const std::string& text) const;
  // How the user's name is written on IRC.
  std::string IrcName() const { return properize(user().name()); }

  bool Visible(const Instance& ir) const;
  bool Occupied(int channel) const;
  std::vector<std::string> NamesIn(int channel) const;
  std::optional<Recipient> FindRecipient(const std::string& text, bool this_channel) const;
  std::optional<Recipient> FindNode(int node, bool this_channel) const;

  Context& context() const { return app_.context(); }
  User& user() const { return context().u(); }
  int node() const { return context().session_context().instance_number(); }
  bool chatop() const { return user().sl() >= config_.chatop_sl; }

  Application& app_;
  Output& out_;
  Input& in_;
  const ChatConfig config_;
  const irc_bridge_config_t irc_;
  // The channel the user is in, from 1 to NUM_CHANNELS, or 0 for none.
  int channel_{0};
  bool actions_enabled_{true};
};

void ChatRoom::Run() {
  RemoveUnusedLocks();
  out_.outstr("\r\n|#2Welcome to the WWIV Chatroom\n\r\n");
  if (!EnterFirstChannel()) {
    return;
  }

  auto& sess = context().session_context();
  TempDisablePause disable_pause(out_);
  sess.in_chatroom(true);
  const auto saved_iia = setiia(std::chrono::milliseconds(500));

  while (!sess.hangup()) {
    setiia(std::chrono::milliseconds(500));
    app_.CheckForHangup();
    if (inst_msg_waiting()) {
      process_inst_msgs();
    }
    out_.ansic(1);
    out_.outstr(config_.color);
    app_.tleft(true);
    sess.chatline(false);
    const auto line = in_.input_text("", false, 255);
    if (line.empty()) {
      ShowIntro();
    } else if (!HandleLine(line)) {
      break;
    }
  }
  setiia(saved_iia);
  AnnounceMove(false);
  sess.in_chatroom(false);
}

bool ChatRoom::HandleLine(const std::string& line) {
  if (actions_enabled_ && HandleAction(line)) {
    return true;
  }
  if (iequals(line, "/q") || iequals(line, "x")) {
    out_.outstr("\r\n|#2Exiting Chatroom\r\n");
    return false;
  }
  if (iequals(line, "/w")) {
    multi_instance();
    out_.nl();
  } else if (iequals(line, "list")) {
    ListActions();
  } else if (iequals(line, "/a")) {
    actions_enabled_ = !actions_enabled_;
    out_.print("|#1[|#9Action mode {}|#1]\r\n", actions_enabled_ ? "enabled" : "disabled");
  } else if (iequals(line, "/s")) {
    Secure();
  } else if (iequals(line, "/u")) {
    Unsecure();
  } else if (iequals(line, "/p")) {
    Page();
  } else if (iequals(line, "/c")) {
    ChangeChannel();
  } else if (line == "?" || line == "/?") {
    out_.print_help_file(CHAT_NOEXT);
  } else if (line.front() == '>') {
    Direct(line.substr(1));
  } else if (line.front() == '/') {
    Whisper(line.substr(1));
  } else {
    out_.outstr("|#1[|#9Message Sent|#1]\r\n");
    SendToChannel(fmt::format("|#9From {:.12}|#1: {}{}", user().name(), config_.color, line));
    SendToIrc(fmt::format("<{}> ", IrcName()), line);
  }
  return true;
}

// If the first word of line is an action, executes it and returns true.
bool ChatRoom::HandleAction(const std::string& line) {
  const auto [word, rest] = split_word(line);
  if (iequals(word, "GA") || iequals(word, "GA's")) {
    GenericAction(rest, word.size() > 2);
    return true;
  }
  for (const auto& action : config_.actions) {
    if (iequals(word, action.word)) {
      if (rest == "?") {
        ShowActionHelp(action);
      } else {
        ExecuteAction(action, rest);
      }
      return true;
    }
  }
  return false;
}

// Returns false if the user didn't enter a channel.
bool ChatRoom::EnterFirstChannel() {
  if (config_.prompt_for_channel) {
    out_.nl();
    out_.outstr("|#1Select a chat channel to enter:\r\n");
    ChangeChannel();
    return channel_ != 0;
  }
  if (user().restrict_iichat() || !CanEnter(config_.channels.front())) {
    out_.outstr("\r\n|#6You may not access inter-instance chat facilities.\r\n");
    out_.pausescr();
    return false;
  }
  EnterChannel(1);
  out_.nl();
  return true;
}

// Lists the channels and prompts for the one to change to.
void ChatRoom::ChangeChannel() {
  RemoveUnusedLocks();
  out_.nl();
  ListChannels();
  out_.nl();
  auto channel = 0;
  while (channel < 1 || channel > NUM_CHANNELS) {
    app_.CheckForHangup();
    if (context().session_context().hangup()) {
      return;
    }
    out_.print("|#1Enter a channel number, 1 to {}, Q to quit: ", NUM_CHANNELS);
    const auto s = in_.input(2);
    if (first_char(s) == 'Q') {
      return;
    }
    channel = to_number<int>(s);
  }
  if (!CanEnter(config_.channels[channel - 1])) {
    return;
  }
  if (File::Exists(LockFile(channel))) {
    if (!chatop() && !so()) {
      out_.outstr("|#1Channel is secured.  You cannot enter it.\r\n");
      return;
    }
    out_.outstr("|#9This channel is secured.  Are you |#1SURE|#9 you wish to enter? ");
    if (!in_.yesno()) {
      return;
    }
  }
  if (channel_) {
    AnnounceMove(false);
  }
  EnterChannel(channel);
}

void ChatRoom::EnterChannel(int channel) {
  channel_ = channel;
  write_inst(channel_loc(channel), 0, INST_FLAGS_NONE);
  // Before the user's name is sent there.
  ShowIrcNotice();
  AnnounceMove(true);
  out_.nl();
  ShowIntro();
}

// Checks if the user meets the requirements of channel (SL, AR, sex and age),
// and says which one if not.
bool ChatRoom::CanEnter(const ChatChannel& channel) const {
  const auto& u = user();
  if (u.sl() < channel.sl && !so()) {
    out_.print("\r\n|#9A security level of |#1{}|#9 is required to access this channel.\r\n",
               channel.sl);
    out_.print("|#9Your security level is |#1{}|#9.\r\n", u.sl());
    return false;
  }
  if (const auto ar = to_upper_case_char(channel.ar);
      ar >= 'A' && ar <= 'P' && !u.has_ar(1 << (ar - 'A'))) {
    out_.print("\r\n|#9The \"|#1{}|#9\" AR is required to access this chat channel.\r\n", ar);
    return false;
  }
  if (chatop()) {
    return true;
  }
  if (channel.sex != 'A' && u.gender() != channel.sex) {
    if (channel.sex == 'M') {
      out_.outstr("\r\n|#9Only |#1males|#9 are allowed in this channel.\r\n");
    } else if (channel.sex == 'F') {
      out_.outstr("\r\n|#9Only |#1females|#9 are allowed in this channel.\r\n");
    } else {
      out_.outstr("\r\n|#6The sysop has configured this channel improperly!\r\n");
    }
    return false;
  }
  if (u.age() < channel.min_age) {
    out_.print("\r\n|#9You must be |#1{}|#9 or older to enter this channel.\r\n", channel.min_age);
    return false;
  }
  if (u.age() > channel.max_age) {
    out_.print("\r\n|#9You must be |#1{}|#9 or younger to enter this channel.\r\n",
               channel.max_age);
    return false;
  }
  return true;
}

void ChatRoom::ListChannels() const {
  for (auto channel = 1; channel <= NUM_CHANNELS; channel++) {
    out_.print("|#1{} |#7-|#9 {}\r\n", channel, config_.channels[channel - 1].name);
    const auto names = NamesIn(channel);
    if (names.empty()) {
      continue;
    }
    if (channel >= 10) {
      out_.outchr(SPACE);
    }
    out_.outstr("    |#9Users in channel: ");
    ShowNames(names);
    out_.outstr(" ");
    if (File::Exists(LockFile(channel))) {
      out_.outstr("|#6[SECURED]");
    }
    out_.nl();
  }
}

void ChatRoom::ListActions() const {
  out_.nl();
  for (const auto& action : config_.actions) {
    out_.print("{:<16.16}", action.word);
  }
  out_.nl();
}

// Displays which channel the user is in, who's in the channel with them,
// whether or not the channel is secured, and tells the user how to obtain help.
void ChatRoom::ShowIntro() const {
  out_.print("|#7You are in {} with: \r\n", config_.channels[channel_ - 1].name);
  if (const auto names = NamesIn(channel_); names.empty()) {
    out_.outstr("|#7You are the only one here.\r\n");
  } else {
    ShowNames(names);
    out_.nl();
  }
  ShowIrcNicks();
  if (channel_ != 1 && File::Exists(LockFile(channel_))) {
    out_.outstr("|#7This channel is |#1secured|#7.\r\n");
  }
  out_.outstr("|#7Type ? for help.\r\n");
}

// Displays names like "A, B and C".
void ChatRoom::ShowNames(const std::vector<std::string>& names) const {
  for (size_t i = 0; i < names.size(); i++) {
    if (i > 0) {
      out_.outstr(i + 1 == names.size() ? " |#7and " : "|#7, ");
    }
    out_.print("|#1{}", names[i]);
  }
}

void ChatRoom::ShowIrcNotice() const {
  if (!OnIrc()) {
    return;
  }
  out_.print("\r\n|#6This channel is linked to {} on IRC.  People there see your name and\r\n"
             "|#6what you say here, and may keep public logs of it.\r\n",
             irc_.irc_channel);
}

void ChatRoom::ShowIrcNicks() const {
  if (!OnIrc()) {
    return;
  }
  auto status = load_irc_bridge_status(*app_.config());
  if (!status.connected) {
    out_.outstr("|#7The link to IRC is down.\r\n");
    return;
  }
  if (status.nicks.empty()) {
    return;
  }
  if (const auto count = status.nicks.size(); count > MAX_IRC_NICKS_SHOWN) {
    status.nicks.resize(MAX_IRC_NICKS_SHOWN);
    status.nicks.push_back(fmt::format("{} more", count - MAX_IRC_NICKS_SHOWN));
  }
  out_.outstr("|#7On IRC: ");
  ShowNames(status.nicks);
  out_.nl();
}

// While this file exists, only chatops may enter the channel.
std::filesystem::path ChatRoom::LockFile(int channel) const {
  return chat_channel_lock_file(app_.bbspath(), channel);
}

void ChatRoom::Secure() const {
  if (channel_ == 1) {
    out_.outstr("|#1[|#9Cannot secure channel 1|#1]\r\n");
    return;
  }
  const auto fn = LockFile(channel_);
  if (File::Exists(fn)) {
    out_.outstr("|#1[|#9Channel already secured!|#1]\r\n");
    return;
  }
  {
    File file(fn);
    if (!file.Open(File::modeReadWrite | File::modeBinary | File::modeCreateFile)) {
      out_.outstr("|#1[|#9Unable to secure channel|#1]\r\n");
      return;
    }
    file.Write(user().name());
  }
  out_.outstr("|#1[|#9Channel Secured|#1]\r\n");
  SendToChannel(fmt::format("\r\n|#1[|#9{} has secured the channel|#1]", user().name()));
}

void ChatRoom::Unsecure() const {
  const auto fn = LockFile(channel_);
  if (!File::Exists(fn)) {
    out_.outstr("|#1[|#9Channel not secured!|#1]\r\n");
    return;
  }
  File::Remove(fn);
  SendToChannel(fmt::format("\r\n|#1[|#9{} has unsecured the channel|#1]", user().name()));
  out_.outstr("|#1[|#9Channel Unsecured|#1]\r\n");
}

// Unsecures the channels that everyone has left.
void ChatRoom::RemoveUnusedLocks() const {
  for (auto channel = 2; channel <= NUM_CHANNELS; channel++) {
    if (const auto fn = LockFile(channel); File::Exists(fn) && !Occupied(channel)) {
      File::Remove(fn);
    }
  }
}

// Asks for a node, and invites the user on it to this channel.
void ChatRoom::Page() const {
  out_.nl();
  multi_instance();
  out_.nl();
  auto n = 0;
  while (n < 1 || n > num_instances()) {
    app_.CheckForHangup();
    if (context().session_context().hangup()) {
      return;
    }
    out_.print("|#2Which instance would you like to page? (1-{}, Q): ", num_instances());
    const auto s = in_.input(3);
    if (first_char(s) == 'Q') {
      return;
    }
    n = to_number<int>(s);
  }
  if (n == node()) {
    out_.outstr("|#1[|#9Cannot page the instance you are on|#1]\r\n");
    return;
  }
  const auto ir = app_.instances().at(n);
  if (!Visible(ir)) {
    out_.print("|#1[|#9There is no user on instance {}|#1]\r\n", n);
    return;
  }
  if (!ir.available() && !so()) {
    out_.outstr("|#1[|#9That user is not available for chat!|#1]\r\n");
    return;
  }
  send_inst_str(n, fmt::format("{} is paging you from Chatroom channel {}.  Type /C from the MAIN "
                               "MENU to enter the Chatroom.",
                               user().name(), channel_));
  out_.outstr("|#1[|#9Page Sent|#1]\r\n");
}

// Handles ">name text", which everyone in the channel sees.
void ChatRoom::Direct(const std::string& line) const {
  const auto to = FindRecipient(line, true);
  if (!to) {
    return;
  }
  if (to->text.empty()) {
    out_.outstr("|#1[|#9Message required after using a / or > command.|#1]\r\n");
    return;
  }
  SendToChannel(fmt::format("|#9From {:.12}|#6 [to {}]|#1: {}{}", user().name(), to->user.name,
                            config_.color, to->text));
  SendToIrc(fmt::format("<{}> ", IrcName()),
            fmt::format("{}: {}", properize(to->user.name), to->text));
  out_.print("|#1[|#9Message directed to {}|#1]\r\n", to->user.name);
}

// Handles "/name text", which only that user sees. They may be anywhere on the BBS.
void ChatRoom::Whisper(const std::string& line) const {
  const auto to = FindRecipient(line, false);
  if (!to) {
    return;
  }
  if (to->text.empty()) {
    out_.outstr("|#1[|#9Message required after using a / or > command.|#1]\r\n");
    return;
  }
  auto text = to->text;
  if (app_.instances().at(to->user.node).in_channel()) {
    text = fmt::format("|#9From {:.12}|#6 [WHISPERED]|#2|#1: {}{}", user().name(), config_.color,
                       to->text);
  }
  send_inst_str(to->user.node, text);
  out_.print("|#1[|#9Message sent only to {}|#1]\r\n", to->user.name);
}

void ChatRoom::GenericAction(const std::string& text, bool possessive) const {
  if (text.empty()) {
    out_.outstr("|#1[|#9A message is required after the GA command|#1]\r\n");
    return;
  }
  out_.outstr("|#1[|#9Generic Action Sent|#1]\r\n");
  SendToChannel(StrCat(config_.color, user().name(), possessive ? "'s" : "", " ", text));
  SendToIrc(StrCat("* ", IrcName(), possessive ? "'s" : "", " "), text);
}

void ChatRoom::ExecuteAction(const ChatAction& action, const std::string& recipient) const {
  const auto name = user().name();
  if (recipient.empty()) {
    if (action.needs_recipient) {
      out_.outstr("This action requires a recipient.\r\n");
      return;
    }
    out_.pl(action.to_user);
    SendToChannel(StrCat(config_.color, expand_action(action.singular, {name})));
    SendToIrc("* ", expand_action(action.singular, {IrcName()}));
    return;
  }

  const auto to = FindRecipient(recipient, true);
  if (!to) {
    return;
  }
  out_.pl(action.to_user);
  send_inst_str(to->user.node,
                StrCat(config_.color, expand_action(action.to_recipient, {name})));
  SendToChannel(StrCat(config_.color, expand_action(action.to_others, {name, to->user.name})),
                to->user.node);
  SendToIrc("* ", expand_action(action.to_others, {IrcName(), properize(to->user.name)}));
}

void ChatRoom::ShowActionHelp(const ChatAction& action) const {
  const std::string name{"|#6[USER]|#1"};
  const std::string recipient{"|#6[RECIPIENT]|#1"};
  out_.print("\r\n|#5Word:|#1 {}\r\n", action.word);
  out_.print("|#5To user:|#1 {}\r\n", action.to_user);
  out_.print("|#5To recipient:|#1 {}\r\n", expand_action(action.to_recipient, {name}));
  out_.print("|#5To everyone else:|#1 {}\r\n", expand_action(action.to_others, {name, recipient}));
  if (action.needs_recipient) {
    out_.outstr("|#5This action requires a recipient.\n\r\n");
    return;
  }
  out_.print("|#5Used singular:|#1 {}\r\n", expand_action(action.singular, {name}));
  out_.outstr("|#5This action does not require a recipient.\n\r\n");
}

// Tells the channel that the user has entered or left it.
void ChatRoom::AnnounceMove(bool arriving) const {
  if (is_chat_invis()) {
    return;
  }
  const auto what = arriving ? "is on the air." : "has signed off.";
  SendToChannel(fmt::format("|#6{} {}", user().name(), what));
  SendToIrc(fmt::format("* {} ", IrcName()), what);
}

void ChatRoom::SendToChannel(const std::string& message, int skip_node) const {
  for (auto i = 1; i <= num_instances(); i++) {
    if (i != node() && i != skip_node &&
        app_.instances().at(i).loc_code() == channel_loc(channel_)) {
      send_inst_str(i, message);
    }
  }
}

void ChatRoom::SendToIrc(const std::string& prefix, const std::string& text) const {
  // Nobody reads what's sent while the link is down.
  if (!OnIrc() || File::Exists(LockFile(channel_)) ||
      !load_irc_bridge_status(*app_.config()).connected) {
    return;
  }
  send_to_irc_bridge(*app_.config(), context().session_context().user_num(), node(),
                     {prefix, text});
}

// Is someone online on this node, as far as the user may know?
bool ChatRoom::Visible(const Instance& ir) const {
  return ir.online() && (!ir.invisible() || so());
}

// Is anyone in channel? Unlike NamesIn, this counts this user, and invisible
// users even if this user may not know about them.
bool ChatRoom::Occupied(int channel) const {
  if (channel == channel_) {
    return true;
  }
  for (auto i = 1; i <= num_instances(); i++) {
    if (i != node() && app_.instances().at(i).loc_code() == channel_loc(channel)) {
      return true;
    }
  }
  return false;
}

// The names of the other users in channel that this user may know about.
std::vector<std::string> ChatRoom::NamesIn(int channel) const {
  std::vector<std::string> names;
  for (auto i = 1; i <= num_instances(); i++) {
    const auto ir = app_.instances().at(i);
    if (i == node() || ir.loc_code() != channel_loc(channel) || (ir.invisible() && !so())) {
      continue;
    }
    if (const auto u = app_.users()->readuser(ir.user_number())) {
      names.push_back(u->name());
    }
  }
  return names;
}

std::optional<Recipient> ChatRoom::FindNode(int n, bool this_channel) const {
  if (n >= 1 && n <= num_instances()) {
    if (const auto ir = app_.instances().at(n); Visible(ir)) {
      if (this_channel && ir.loc_code() != channel_loc(channel_)) {
        out_.outstr("|#1[|#9That user is not in this chat channel|#1]\r\n");
        return std::nullopt;
      }
      if (const auto u = app_.users()->readuser(ir.user_number())) {
        return Recipient{{n, u->name()}, {}};
      }
    }
  }
  out_.print("|#1[|#9There is no user on instance {}|#1]\r\n", n);
  return std::nullopt;
}

// Finds the user that text starts with, which is a node number, a name, or
// enough of the start of a name to tell it from the others. Says so if there's
// none.
//
// Names can have spaces, so more than one run of words may match. A full name
// is used before the start of one, and a longer match before a shorter one. If
// it's the full name of someone who isn't here, a shorter match is somebody
// else, who mustn't get the message.
std::optional<Recipient> ChatRoom::FindRecipient(const std::string& text, bool this_channel) const {
  if (text.empty() || text.front() == ' ') {
    return std::nullopt;
  }
  const auto [first, rest] = split_word(text);
  if (const auto n = parse_number<int>(first)) {
    auto to = FindNode(*n, this_channel);
    if (to) {
      to->text = rest;
    }
    return to;
  }

  std::vector<OnlineUser> online;
  for (auto i = 1; i <= num_instances(); i++) {
    const auto ir = app_.instances().at(i);
    if (!Visible(ir) || (this_channel && ir.loc_code() != channel_loc(channel_))) {
      continue;
    }
    if (const auto u = app_.users()->readuser(ir.user_number())) {
      online.push_back({i, u->name()});
    }
  }

  // The runs of words that text starts with, and what follows each.
  std::vector<std::pair<std::string, std::string>> runs;
  for (auto [name, after] = split_word(text); name.size() <= MAX_NAME_LEN;) {
    runs.emplace_back(name, after);
    if (after.empty()) {
      break;
    }
    const auto [word, rest_of_line] = split_word(after);
    name = StrCat(name, " ", word);
    after = rest_of_line;
  }
  // Longest first.
  std::reverse(runs.begin(), runs.end());

  auto partial_end = runs.end();
  for (auto it = runs.begin(); it != runs.end(); ++it) {
    for (const auto& u : online) {
      if (iequals(u.name, it->first)) {
        return Recipient{u, it->second};
      }
    }
    if (app_.names()->FindUser(it->first) != 0) {
      partial_end = it;
      break;
    }
  }

  auto ambiguous = false;
  for (auto it = runs.begin(); it != partial_end && !ambiguous; ++it) {
    const auto prefix = ToStringUpperCase(it->first);
    std::vector<OnlineUser> matches;
    for (const auto& u : online) {
      if (ToStringUpperCase(u.name).starts_with(prefix)) {
        matches.push_back(u);
      }
    }
    if (matches.size() == 1) {
      return Recipient{matches.front(), it->second};
    }
    ambiguous = !matches.empty();
  }

  if (ambiguous) {
    out_.outstr("|#1[|#9More than one user matches that name|#1]\r\n");
  } else if (this_channel) {
    out_.outstr("|#1[|#9That user is not in this chat channel|#1]\r\n");
  } else {
    out_.outstr("|#1[|#9Specified user is not online|#1]\r\n");
  }
  return std::nullopt;
}

} // namespace

void chat_room() {
  const IniFile ini(FilePath(a()->bbspath(), CHAT_INI), "CHAT");
  if (!ini.IsOpen()) {
    bout.outstr("|#6[CHAT] SECTION MISSING IN CHAT.INI - ALERT THE SYSOP IMMEDIATELY!\r\n");
    bout.pausescr();
    return;
  }
  ChatRoom room(*a(), bout, bin, ChatConfig(ini, a()->sess().instance_number()),
                load_irc_bridge_config(IniFile(ini.path(), "IRC")));
  room.Run();
}
