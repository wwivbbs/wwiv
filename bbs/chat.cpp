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
#include "bbs/chat_view.h"
#include "bbs/instmsg.h"
#include "bbs/multinst.h"
#include "common/input.h"
#include "common/output.h"
#include "common/pause.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/inifile.h"
#include "core/scope_exit.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "local_io/keycodes.h"
#include "sdk/chat_line.h"
#include "sdk/filenames.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "sdk/irc_bridge.h"
#include "sdk/names.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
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
  // How much of what's said there to keep.
  int history_lines{0};
};

// A command that sends text to the channel, like /wave. Each %s in the text is
// replaced by the name of the user, then of the recipient.
struct ChatAction {
  bool needs_recipient{false};
  std::string word;
  // Only the user sees this.
  std::string to_user;
  std::string to_others;
  std::string singular;
};

struct ChatConfig {
  explicit ChatConfig(const IniFile& ini);

  // SL needed to enter secured channels and to skip the sex and age checks.
  int chatop_sl;
  bool prompt_for_channel;
  std::array<ChatChannel, NUM_CHANNELS> channels;
  std::vector<ChatAction> actions;
};

char first_char(const std::string& s) { return s.empty() ? '\0' : s.front(); }

ChatConfig::ChatConfig(const IniFile& ini)
    // No user has an SL of 256.
    : chatop_sl(ini.value<int>("CHATOP_SL", 256)),
      prompt_for_channel(ini.value<bool>("CH_PROMPT")) {
  auto num = 0;
  for (auto& c : channels) {
    const auto key = StrCat("CH", ++num);
    c.name = StringTrim(ini.value<std::string>(StrCat(key, "A")));
    c.sl = ini.value<int>(StrCat(key, "B"));
    c.ar = first_char(ini.value<std::string>(StrCat(key, "C")));
    if (c.ar == '0') {
      c.ar = 0;
    }
    c.sex = first_char(ini.value<std::string>(StrCat(key, "D")));
    c.min_age = ini.value<int>(StrCat(key, "E"));
    c.max_age = ini.value<int>(StrCat(key, "F"));
    c.history_lines = chat_history_lines(ini, num);
  }

  const auto num_actions = ini.value<int>("NUM_ACTIONS");
  for (auto i = 1; i <= num_actions; i++) {
    ChatAction action;
    action.needs_recipient = ini.value<int>(StrCat(i, "A")) != 0;
    action.word = ini.value<std::string>(StrCat(i, "B"));
    action.to_user = ini.value<std::string>(StrCat(i, "C"));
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

// How many lines of a channel's history to show when the user enters it, and
// for /history.
constexpr int HISTORY_ON_JOINING = 10;
constexpr int HISTORY_LINES_SHOWN = 50;

// The longest name that fits in userrec.
constexpr size_t MAX_NAME_LEN = 30;

constexpr int channel_loc(int channel) { return channel + INST_LOC_CH1 - 1; }

struct OnlineUser {
  int node;
  int user_number;
  std::string name;

  bool SameAs(const OnlineUser& o) const { return node == o.node && user_number == o.user_number; }
};

// Who a command is for, and the text after the name.
struct Recipient {
  OnlineUser user;
  std::string text;
};

class ChatRoom {
public:
  ChatRoom(Application& app, Output& out, Input& in, ChatConfig config, irc_bridge_config_t irc)
      : app_(app), out_(out), in_(in), config_(std::move(config)), irc_(std::move(irc)),
        view_(std::make_unique<LineChatView>(out, in, app.context().u())) {}

  void Run();

private:
  typedef void (ChatRoom::*CommandFn)(const std::string& args);
  struct Command {
    std::string_view word;
    CommandFn fn;
  };
  static const std::vector<Command> commands_;

  // Handles a line the user typed. Returns false to leave the chatroom.
  bool HandleLine(const std::string& line);
  // Handles a message for this node, which may arrive while the user is typing.
  void HandleMessage(const instance_message_t& m);
  std::string Prompt() const;

  // The commands. args is what follows the word.
  void Help(const std::string& args);
  void Join(const std::string& args);
  void List(const std::string& args);
  void Who(const std::string& args);
  void Me(const std::string& args);
  void Msg(const std::string& args);
  void Reply(const std::string& args);
  void Page(const std::string& args);
  void Lock(const std::string& args);
  void Unlock(const std::string& args);
  void ListActions(const std::string& args);
  void History(const std::string& args);

  bool EnterFirstChannel();
  // Lists the channels and asks for one. Returns 0 if the user doesn't pick one.
  int AskForChannel();
  std::optional<int> FindChannel(const std::string& text) const;
  bool ChangeChannel(int channel);
  void EnterChannel(int channel);
  bool CanEnter(const ChatChannel& channel) const;
  void ListChannels() const;
  void ShowIntro() const;
  // Shows the last lines said in this channel, up to max of them.
  void ShowHistory(int max);

  void RemoveUnusedLocks() const;
  std::filesystem::path LockFile(int channel) const;

  void Whisper(const OnlineUser& to, const std::string& text);
  bool HandleAction(const std::string& word, const std::string& args);
  bool RefuseWhilePrivate() const;
  void ShowActionHelp(const ChatAction& action) const;
  void AnnounceMove(bool arriving) const;
  chat_line_t NewLine(chat_line_type_t type, const std::string& text) const;
  // Shows what the user said, and sends it to the channel.
  void Say(chat_line_type_t type, const std::string& text) const;
  // Sends line to everyone else in this channel.
  void SendToChannel(const chat_line_t& line) const;

  // Is this channel linked to IRC? The link may be down.
  bool OnIrc() const { return irc_.enabled && channel_ == irc_.chat_channel; }
  void ShowIrcNotice() const;
  void ShowIrcNicks() const;
  // Sends line to IRC, if this channel is linked to it and isn't secured.
  void SendToIrc(const chat_line_t& line) const;

  // The user's name, as others see it.
  std::string Name() const { return properize(user().name()); }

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
  const std::unique_ptr<ChatView> view_;
  // The channel the user is in, from 1 to NUM_CHANNELS, or 0 for none.
  int channel_{0};
  // While set, what the user types goes only to them.
  std::optional<OnlineUser> private_to_;
  // Who sent the last private message, for /reply.
  std::optional<OnlineUser> last_whisper_;
  // Did last_whisper_ change to someone else while the user was typing? They
  // may be answering the one before.
  bool reply_changed_{false};
  // The lines that the last ShowHistory showed.
  std::vector<chat_line_t> shown_history_;
};

const std::vector<ChatRoom::Command> ChatRoom::commands_{
    {"?", &ChatRoom::Help},          {"help", &ChatRoom::Help}, {"join", &ChatRoom::Join},
    {"c", &ChatRoom::Join},          {"list", &ChatRoom::List}, {"who", &ChatRoom::Who},
    {"w", &ChatRoom::Who},           {"me", &ChatRoom::Me},     {"msg", &ChatRoom::Msg},
    {"reply", &ChatRoom::Reply},     {"r", &ChatRoom::Reply},   {"page", &ChatRoom::Page},
    {"p", &ChatRoom::Page},          {"lock", &ChatRoom::Lock}, {"s", &ChatRoom::Lock},
    {"unlock", &ChatRoom::Unlock},   {"u", &ChatRoom::Unlock},  {"actions", &ChatRoom::ListActions},
    {"history", &ChatRoom::History},
};

// Displays names like "A, B and C".
std::string format_names(const std::vector<std::string>& names) {
  std::string out;
  for (size_t i = 0; i < names.size(); i++) {
    if (i > 0) {
      out += i + 1 == names.size() ? " |#7and " : "|#7, ";
    }
    out += StrCat("|#1", names[i]);
  }
  return out;
}

void ChatRoom::Run() {
  RemoveUnusedLocks();
  out_.outstr("\r\n|#2Welcome to the WWIV Chatroom\n\r\n");
  // Notice() would draw the pause prompt again, as if the user had typed it.
  TempDisablePause disable_pause(out_);
  if (!EnterFirstChannel()) {
    return;
  }

  auto& sess = context().session_context();
  sess.in_chatroom(true);
  set_inst_msg_handler([this](const instance_message_t& m) { HandleMessage(m); });
  ScopeExit clear_handler([] { set_inst_msg_handler({}); });
  const auto saved_iia = setiia(std::chrono::milliseconds(500));

  while (!sess.hangup()) {
    setiia(std::chrono::milliseconds(500));
    app_.CheckForHangup();
    if (inst_msg_waiting()) {
      process_inst_msgs();
    }
    app_.tleft(true);
    sess.chatline(false);
    reply_changed_ = false;
    const auto line = StringTrim(view_->ReadLine(Prompt()));
    if (!line.empty() && !HandleLine(line)) {
      break;
    }
  }
  setiia(saved_iia);
  AnnounceMove(false);
  sess.in_chatroom(false);
}

std::string ChatRoom::Prompt() const {
  return private_to_ ? fmt::format("[to {}] ", private_to_->name) : "> ";
}

bool ChatRoom::HandleLine(const std::string& line) {
  if (iequals(line, "/q") || iequals(line, "/quit") || iequals(line, "x")) {
    out_.outstr("\r\n|#2Exiting Chatroom\r\n");
    return false;
  }
  if (line.front() != '/') {
    if (private_to_) {
      Whisper(*private_to_, line);
    } else {
      Say(chat_line_type_t::message, line);
    }
    return true;
  }
  const auto [word, args] = split_word(line.substr(1));
  for (const auto& c : commands_) {
    if (iequals(word, c.word)) {
      (this->*c.fn)(args);
      return true;
    }
  }
  if (!HandleAction(word, args)) {
    view_->Notice(fmt::format("|#6There is no command /{}.  Type /help for a list.", word));
  }
  return true;
}

void ChatRoom::HandleMessage(const instance_message_t& m) {
  if (m.message_type == instance_message_type_t::system) {
    view_->Notice(StrCat("|#6[SYSTEM ANNOUNCEMENT]|#1 ", m.message));
    return;
  }
  if (m.message_type == instance_message_type_t::user) {
    // From outside of chat. It may be to everyone, like "Rob Just logged on!",
    // so it's not something to /reply to.
    view_->Notice(fmt::format("|#1{} ({})|#0> |#2{}", app_.names()->UserName(m.from_user),
                              m.from_instance, m.message));
    return;
  }
  const auto line = chat_line_from_json(m.message);
  if (!line) {
    return;
  }
  // Sent just before the history was read, so it's in both.
  if (const auto it = std::ranges::find(shown_history_, *line); it != shown_history_.end()) {
    shown_history_.erase(it);
    return;
  }
  if (line->type == chat_line_type_t::whisper) {
    const OnlineUser from{m.from_instance, m.from_user, line->from};
    if (last_whisper_ && !last_whisper_->SameAs(from) && view_->IsTyping()) {
      reply_changed_ = true;
    }
    last_whisper_ = from;
  }
  view_->Add(*line);
}

void ChatRoom::Help(const std::string&) {
  view_->Run([this] { out_.print_help_file(CHAT_NOEXT); });
}

void ChatRoom::Who(const std::string&) {
  view_->Run([this] {
    multi_instance();
    out_.nl();
    ShowIrcNicks();
  });
}

void ChatRoom::List(const std::string&) {
  view_->Run([this] {
    RemoveUnusedLocks();
    ListChannels();
  });
}

void ChatRoom::Me(const std::string& args) {
  if (args.empty()) {
    view_->Notice("|#6Say what you do, like: /me waves");
    return;
  }
  if (RefuseWhilePrivate()) {
    return;
  }
  Say(chat_line_type_t::action, StrCat(Name(), " ", args));
}

// Everyone in the channel sees an action, so don't send one while the user has
// been told that only one person sees what they type.
bool ChatRoom::RefuseWhilePrivate() const {
  if (!private_to_) {
    return false;
  }
  view_->Notice(fmt::format("|#6The whole channel would see that, so it wasn't sent.  Type /msg to "
                            "stop talking privately to {} first.",
                            private_to_->name));
  return true;
}

// "/msg name text" sends one private message. "/msg name" sends all that
// follows to them, until "/msg".
void ChatRoom::Msg(const std::string& args) {
  if (args.empty()) {
    if (private_to_) {
      view_->Notice("|#9You're talking to the channel again.");
      private_to_.reset();
    } else {
      view_->Notice("|#6Say who it's for, like: /msg Rob hello");
    }
    return;
  }
  const auto to = FindRecipient(args, false);
  if (!to) {
    return;
  }
  if (!to->text.empty()) {
    Whisper(to->user, to->text);
    return;
  }
  private_to_ = to->user;
  view_->Notice(fmt::format("|#9Only |#1{}|#9 sees what you type now.  Type /msg to go back to the "
                            "channel.",
                            to->user.name));
}

void ChatRoom::Reply(const std::string& args) {
  if (!last_whisper_) {
    view_->Notice("|#6Nobody has sent you a private message.");
  } else if (args.empty()) {
    view_->Notice(fmt::format("|#6Say what to tell {}, like: /reply hello", last_whisper_->name));
  } else if (reply_changed_) {
    view_->Notice(fmt::format("|#6{} sent you a private message while you were typing, so this "
                              "wasn't sent.  Type /reply again to answer them.",
                              last_whisper_->name));
  } else {
    Whisper(*last_whisper_, args);
  }
}

// Returns false if the user didn't enter a channel.
bool ChatRoom::EnterFirstChannel() {
  if (config_.prompt_for_channel) {
    out_.nl();
    out_.outstr("|#1Select a chat channel to enter:\r\n");
    const auto channel = AskForChannel();
    return channel != 0 && ChangeChannel(channel);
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

int ChatRoom::AskForChannel() {
  RemoveUnusedLocks();
  out_.nl();
  ListChannels();
  out_.nl();
  auto channel = 0;
  while (channel < 1 || channel > NUM_CHANNELS) {
    app_.CheckForHangup();
    if (context().session_context().hangup()) {
      return 0;
    }
    out_.print("|#1Enter a channel number, 1 to {}, Q to quit: ", NUM_CHANNELS);
    const auto s = in_.input(2);
    if (first_char(s) == 'Q') {
      return 0;
    }
    channel = to_number<int>(s);
  }
  return channel;
}

// Finds a channel by its number, its name, or the start of its name if no other
// one starts with that.
std::optional<int> ChatRoom::FindChannel(const std::string& text) const {
  if (const auto n = parse_number<int>(text)) {
    return *n >= 1 && *n <= NUM_CHANNELS ? n : std::nullopt;
  }
  const auto prefix = ToStringUpperCase(text);
  std::optional<int> found;
  auto matches = 0;
  for (auto channel = 1; channel <= NUM_CHANNELS; channel++) {
    const auto name = ToStringUpperCase(config_.channels[channel - 1].name);
    if (name == prefix) {
      return channel;
    }
    if (name.starts_with(prefix)) {
      found = channel;
      matches++;
    }
  }
  return matches == 1 ? found : std::nullopt;
}

void ChatRoom::Join(const std::string& args) {
  if (args.empty()) {
    view_->Run([this] {
      if (const auto channel = AskForChannel()) {
        ChangeChannel(channel);
      }
    });
    return;
  }
  const auto channel = FindChannel(args);
  if (!channel) {
    view_->Notice(fmt::format("|#6There is no channel {}.  Type /list to see them.", args));
    return;
  }
  view_->Run([&] { ChangeChannel(*channel); });
}

// Returns false if the user may not enter it.
bool ChatRoom::ChangeChannel(int channel) {
  RemoveUnusedLocks();
  if (!CanEnter(config_.channels[channel - 1])) {
    return false;
  }
  if (channel != channel_ && File::Exists(LockFile(channel))) {
    if (!chatop() && !so()) {
      out_.outstr("|#1Channel is secured.  You cannot enter it.\r\n");
      return false;
    }
    out_.outstr("|#9This channel is secured.  Are you |#1SURE|#9 you wish to enter? ");
    if (!in_.yesno()) {
      return false;
    }
  }
  if (channel == channel_) {
    ShowIntro();
    return true;
  }
  if (channel_) {
    AnnounceMove(false);
  }
  EnterChannel(channel);
  return true;
}

void ChatRoom::EnterChannel(int channel) {
  channel_ = channel;
  write_inst(channel_loc(channel), 0, INST_FLAGS_NONE);
  // Before the user's name is sent there.
  ShowIrcNotice();
  AnnounceMove(true);
  out_.nl();
  ShowIntro();
  ShowHistory(HISTORY_ON_JOINING);
}

void ChatRoom::ShowHistory(int max) {
  const auto keep = config_.channels[channel_ - 1].history_lines;
  shown_history_ = read_chat_history(*app_.config(), channel_, std::min(max, keep));
  // The lines only have the time, so say which day they're from if it isn't today.
  const auto day = [](const DateTime& dt) { return dt.to_string("%m/%d/%Y"); };
  auto last_day = day(DateTime::now());
  for (const auto& line : shown_history_) {
    if (const auto d = day(DateTime::from_daten(line.when)); d != last_day) {
      view_->Notice(StrCat("|#9", d));
      last_day = d;
    }
    view_->Add(line);
  }
}

// Shows the last lines said in this channel. args is how many, if it's not empty.
void ChatRoom::History(const std::string& args) {
  const auto max = args.empty() ? std::optional<int>(HISTORY_LINES_SHOWN) : parse_number<int>(args);
  if (!max || *max < 1) {
    view_->Notice("|#6Say how many lines to show, like: /history 50");
    return;
  }
  if (config_.channels[channel_ - 1].history_lines == 0) {
    view_->Notice("|#6This channel doesn't keep a history.");
    return;
  }
  ShowHistory(*max);
  if (shown_history_.empty()) {
    view_->Notice("|#9Nothing has been said here yet.");
  }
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
    out_.outstr(StrCat(format_names(names), " "));
    if (File::Exists(LockFile(channel))) {
      out_.outstr("|#6[SECURED]");
    }
    out_.nl();
  }
}

void ChatRoom::ListActions(const std::string&) {
  view_->Run([this] {
    out_.nl();
    for (const auto& action : config_.actions) {
      out_.print("/{:<15.15}", ToStringLowerCase(action.word));
    }
    out_.nl();
  });
}

// Displays which channel the user is in, who's in the channel with them,
// whether or not the channel is secured, and tells the user how to obtain help.
void ChatRoom::ShowIntro() const {
  out_.print("|#7You are in {} with: \r\n", config_.channels[channel_ - 1].name);
  if (const auto names = NamesIn(channel_); names.empty()) {
    out_.outstr("|#7You are the only one here.\r\n");
  } else {
    out_.pl(format_names(names));
  }
  ShowIrcNicks();
  if (channel_ != 1 && File::Exists(LockFile(channel_))) {
    out_.outstr("|#7This channel is |#1secured|#7.\r\n");
  }
  out_.outstr("|#7Type /help for help.\r\n");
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
  out_.pl(StrCat("|#7On IRC: ", format_names(status.nicks)));
}

// While this file exists, only chatops may enter the channel.
std::filesystem::path ChatRoom::LockFile(int channel) const {
  return chat_channel_lock_file(app_.bbspath(), channel);
}

void ChatRoom::Lock(const std::string&) {
  if (channel_ == 1) {
    view_->Notice("|#6You can't secure channel 1.");
    return;
  }
  const auto fn = LockFile(channel_);
  if (File::Exists(fn)) {
    view_->Notice("|#6This channel is already secured.");
    return;
  }
  {
    File file(fn);
    if (!file.Open(File::modeReadWrite | File::modeBinary | File::modeCreateFile)) {
      view_->Notice("|#6Unable to secure this channel.");
      return;
    }
    file.Write(user().name());
  }
  const auto line = NewLine(chat_line_type_t::notice, StrCat(Name(), " secured the channel"));
  view_->AddOwn(line);
  SendToChannel(line);
}

void ChatRoom::Unlock(const std::string&) {
  const auto fn = LockFile(channel_);
  if (!File::Exists(fn)) {
    view_->Notice("|#6This channel isn't secured.");
    return;
  }
  File::Remove(fn);
  const auto line = NewLine(chat_line_type_t::notice, StrCat(Name(), " unsecured the channel"));
  view_->AddOwn(line);
  SendToChannel(line);
}

// Unsecures the channels that everyone has left.
void ChatRoom::RemoveUnusedLocks() const {
  for (auto channel = 2; channel <= NUM_CHANNELS; channel++) {
    if (const auto fn = LockFile(channel); File::Exists(fn) && !Occupied(channel)) {
      File::Remove(fn);
    }
  }
}

// Invites someone to this channel. Asks for a node if args is empty.
void ChatRoom::Page(const std::string& args) {
  auto n = 0;
  if (!args.empty()) {
    const auto to = FindRecipient(args, false);
    if (!to) {
      return;
    }
    n = to->user.node;
  } else {
    view_->Run([&] {
      multi_instance();
      out_.nl();
      while (n < 1 || n > num_instances()) {
        app_.CheckForHangup();
        if (context().session_context().hangup()) {
          n = 0;
          return;
        }
        out_.print("|#2Which instance would you like to page? (1-{}, Q): ", num_instances());
        const auto s = in_.input(3);
        if (first_char(s) == 'Q') {
          n = 0;
          return;
        }
        n = to_number<int>(s);
      }
    });
    if (n == 0) {
      return;
    }
  }
  if (n == node()) {
    view_->Notice("|#6You can't page yourself.");
    return;
  }
  const auto ir = app_.instances().at(n);
  if (!Visible(ir)) {
    view_->Notice(fmt::format("|#6There is no user on instance {}.", n));
    return;
  }
  if (!ir.available() && !so()) {
    view_->Notice("|#6That user is not available for chat.");
    return;
  }
  send_inst_str(n, fmt::format("{} is paging you from Chatroom channel {}.  Type /C from the MAIN "
                               "MENU to enter the Chatroom.",
                               user().name(), channel_));
  view_->Notice("|#9Page sent.");
}

// Sends text to one person, who may be anywhere on the BBS.
void ChatRoom::Whisper(const OnlineUser& to, const std::string& text) {
  const auto ir = app_.instances().at(to.node);
  // Someone else may be on that node by now, and mustn't get it.
  if (!ir.online() || ir.user_number() != to.user_number) {
    view_->Notice(fmt::format("|#6{} is no longer online, so this wasn't sent.", to.name));
    if (private_to_ && private_to_->SameAs(to)) {
      // Don't go back to the channel by itself. They may be typing the next line.
      view_->Notice("|#9Type /msg to go back to the channel.");
    }
    return;
  }
  if (ir.in_channel()) {
    send_chat_line_to_node(*app_.config(), to.node, NewLine(chat_line_type_t::whisper, text),
                           context().session_context().user_num(), node());
  } else {
    send_inst_str(to.node, text);
  }
  view_->Notice(fmt::format("|#6[to {}]|#1 {}", to.name, text));
}

// If word is an action, does it and returns true.
bool ChatRoom::HandleAction(const std::string& word, const std::string& args) {
  const auto action =
      std::find_if(config_.actions.begin(), config_.actions.end(),
                   [&](const ChatAction& a) { return iequals(word, StringTrim(a.word)); });
  if (action == config_.actions.end()) {
    return false;
  }
  if (args == "?") {
    ShowActionHelp(*action);
    return true;
  }
  if (RefuseWhilePrivate()) {
    return true;
  }
  std::string text;
  if (!args.empty()) {
    const auto to = FindRecipient(args, true);
    if (!to) {
      return true;
    }
    text = expand_action(action->to_others, {Name(), to->user.name});
  } else if (action->needs_recipient) {
    view_->Notice(fmt::format("|#6Say who it's for, like: /{} Rob", ToStringLowerCase(word)));
    return true;
  } else {
    text = expand_action(action->singular, {Name()});
  }
  Say(chat_line_type_t::action, text);
  if (!action->to_user.empty()) {
    view_->Notice(StrCat("|#9", action->to_user));
  }
  return true;
}

void ChatRoom::ShowActionHelp(const ChatAction& action) const {
  const std::string name{"|#6[USER]|#1"};
  const std::string recipient{"|#6[RECIPIENT]|#1"};
  view_->Run([&] {
    out_.print("\r\n|#5Word:|#1 {}\r\n", action.word);
    out_.print("|#5To user:|#1 {}\r\n", action.to_user);
    out_.print("|#5To everyone:|#1 {}\r\n", expand_action(action.to_others, {name, recipient}));
    if (action.needs_recipient) {
      out_.outstr("|#5This action requires a recipient.\n\r\n");
      return;
    }
    out_.print("|#5Used singular:|#1 {}\r\n", expand_action(action.singular, {name}));
    out_.outstr("|#5This action does not require a recipient.\n\r\n");
  });
}

chat_line_t ChatRoom::NewLine(chat_line_type_t type, const std::string& text) const {
  return {type, daten_t_now(), Name(), chat_source_t::local, text};
}

// Tells the channel that the user has entered or left it.
void ChatRoom::AnnounceMove(bool arriving) const {
  if (is_chat_invis()) {
    return;
  }
  const auto line =
      NewLine(chat_line_type_t::notice, StrCat(Name(), arriving ? " joined" : " left"));
  SendToChannel(line);
  SendToIrc(line);
}

void ChatRoom::Say(chat_line_type_t type, const std::string& text) const {
  const auto line = NewLine(type, text);
  view_->AddOwn(line);
  SendToChannel(line);
  SendToIrc(line);
}

void ChatRoom::SendToChannel(const chat_line_t& line) const {
  send_chat_line(*app_.config(), channel_, line, config_.channels[channel_ - 1].history_lines,
                 context().session_context().user_num(), node());
}

void ChatRoom::SendToIrc(const chat_line_t& line) const {
  // Nobody reads what's sent while the link is down.
  if (!OnIrc() || File::Exists(LockFile(channel_)) ||
      !load_irc_bridge_status(*app_.config()).connected) {
    return;
  }
  send_to_irc_bridge(*app_.config(), context().session_context().user_num(), node(), line);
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
      names.push_back(properize(u->name()));
    }
  }
  return names;
}

std::optional<Recipient> ChatRoom::FindNode(int n, bool this_channel) const {
  if (n >= 1 && n <= num_instances()) {
    if (const auto ir = app_.instances().at(n); Visible(ir)) {
      if (this_channel && ir.loc_code() != channel_loc(channel_)) {
        view_->Notice("|#6That user is not in this chat channel.");
        return std::nullopt;
      }
      if (const auto u = app_.users()->readuser(ir.user_number())) {
        return Recipient{{n, ir.user_number(), properize(u->name())}, {}};
      }
    }
  }
  view_->Notice(fmt::format("|#6There is no user on instance {}.", n));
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
      online.push_back({i, ir.user_number(), properize(u->name())});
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

  std::vector<std::string> ambiguous;
  for (auto it = runs.begin(); it != partial_end && ambiguous.empty(); ++it) {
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
    for (const auto& u : matches) {
      ambiguous.push_back(u.name);
    }
  }

  if (!ambiguous.empty()) {
    view_->Notice(StrCat("|#6More than one user matches that name: ", format_names(ambiguous)));
  } else if (this_channel) {
    view_->Notice("|#6That user is not in this chat channel.");
  } else {
    view_->Notice("|#6That user is not online.");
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
  ChatRoom room(*a(), bout, bin, ChatConfig(ini),
                load_irc_bridge_config(IniFile(ini.path(), "IRC")));
  room.Run();
}
