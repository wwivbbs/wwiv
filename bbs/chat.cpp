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
#include "bbs/chat_config.h"
#include "bbs/chat_users.h"
#include "bbs/chat_view.h"
#include "bbs/instmsg.h"
#include "bbs/multinst.h"
#include "common/input.h"
#include "common/output.h"
#include "common/pause.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/inifile.h"
#include "core/log.h"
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

#include <algorithm>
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
using namespace wwiv::stl;
using namespace wwiv::strings;

namespace {

// How many of the people on IRC to list.
constexpr size_t MAX_IRC_NICKS_SHOWN = 20;

// How many lines of a channel's history to show when the user enters it, and
// for /history. Only for a view that doesn't scroll back, since the others show
// all of it.
constexpr int HISTORY_ON_JOINING = 10;
constexpr int HISTORY_LINES_SHOWN = 50;

class ChatRoom {
public:
  ChatRoom(Application& app, Output& out, Input& in, ChatConfig config, irc_bridge_config_t irc)
      : app_(app), out_(out), in_(in), config_(std::move(config)), irc_(std::move(irc)),
        users_(app), view_(std::make_unique<LineChatView>(out, in, app.context().u())) {}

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

  // The channel to start in, or 0 if the user can't enter it or doesn't pick one.
  int AskForFirstChannel();
  // Lists the channels and asks for one. Returns 0 if the user doesn't pick one.
  int AskForChannel();
  bool MayEnter(int channel);
  void EnterChannel(int channel);
  bool CanEnter(const ChatChannel& channel) const;
  // Pauses after each screen if the user has that on, even in line mode.
  void ListChannels();
  void ShowIntro() const;
  // Shows the last lines said in this channel, up to max of them.
  void ShowHistory(int max);

  void RemoveUnusedLocks() const;
  std::filesystem::path LockFile(int channel) const;

  void Whisper(const ChatUser& to, const std::string& text);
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
  // Empty if the channel isn't linked to IRC.
  std::string IrcNicks() const;
  // Sends line to IRC, if this channel is linked to it and isn't secured.
  void SendToIrc(const chat_line_t& line) const;

  // The user's name, as others see it.
  std::string Name() const { return properize(user().name()); }

  // Finds who a command is for. Tells the user if there's no such person.
  std::optional<ChatRecipient> FindRecipient(const std::string& text, int channel) const;

  Context& context() const { return app_.context(); }
  User& user() const { return context().u(); }
  int node() const { return context().session_context().instance_number(); }
  bool chatop() const { return user().sl() >= config_.chatop_sl; }

  Application& app_;
  Output& out_;
  Input& in_;
  const ChatConfig config_;
  const irc_bridge_config_t irc_;
  const ChatUsers users_;
  std::unique_ptr<ChatView> view_;
  // Set in line mode, except while ListChannels runs.
  std::optional<TempDisablePause> disable_pause_;
  // The channel the user is in, or 0 for none.
  int channel_{0};
  // While set, what the user types goes only to them.
  std::optional<ChatUser> private_to_;
  // Who sent the last private message, for /reply.
  std::optional<ChatUser> last_whisper_;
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

void ChatRoom::Run() {
  RemoveUnusedLocks();
  out_.outstr("\r\n|#2Welcome to the WWIV Chatroom\n\r\n");
  const auto first_channel = AskForFirstChannel();
  if (first_channel == 0) {
    return;
  }

  auto& sess = context().session_context();
  if (user().ansi() && user().full_screen_chat() && FullChatView::Fits(out_, user())) {
    view_ = std::make_unique<FullChatView>(out_, in_, user());
  } else {
    // Notice() would draw the pause prompt again, as if the user had typed it.
    disable_pause_.emplace(out_);
  }
  EnterChannel(first_channel);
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
  // It uses view_.
  set_inst_msg_handler({});
  view_.reset();
  out_.outstr("\r\n|#2Exiting Chatroom\r\n");
}

std::string ChatRoom::Prompt() const {
  return private_to_ ? fmt::format("[to {}] ", private_to_->name) : "> ";
}

bool ChatRoom::HandleLine(const std::string& line) {
  if (iequals(line, "/q") || iequals(line, "/quit")) {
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
    const ChatUser from{m.from_instance, m.from_user, line->from};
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
    if (const auto nicks = IrcNicks(); !nicks.empty()) {
      out_.pl(nicks);
    }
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
  const auto to = FindRecipient(args, 0);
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

int ChatRoom::AskForFirstChannel() {
  if (config_.prompt_for_channel) {
    out_.nl();
    out_.outstr("|#1Select a chat channel to enter:\r\n");
    const auto channel = AskForChannel();
    return channel != 0 && MayEnter(channel) ? channel : 0;
  }
  if (user().restrict_iichat() || !CanEnter(config_.channels.front())) {
    out_.outstr("\r\n|#6You may not access inter-instance chat facilities.\r\n");
    out_.pausescr();
    return 0;
  }
  return 1;
}

int ChatRoom::AskForChannel() {
  RemoveUnusedLocks();
  out_.nl();
  ListChannels();
  out_.nl();
  for (;;) {
    app_.CheckForHangup();
    if (context().session_context().hangup()) {
      return 0;
    }
    out_.outstr("|#1Enter a channel's name or number, Q to quit: ");
    const auto text = StringTrim(in_.input(30));
    if (text == "Q") {
      return 0;
    }
    if (const auto channel = config_.FindChannel(text)) {
      return *channel;
    }
  }
}

void ChatRoom::Join(const std::string& args) {
  std::optional<int> channel;
  if (args.empty()) {
    view_->Run([&] { channel = AskForChannel(); }, false);
    if (channel == 0) {
      return;
    }
  } else if (channel = config_.FindChannel(args); !channel) {
    view_->Notice(fmt::format("|#6There is no channel {}.  Type /list to see them.", args));
    return;
  }
  if (*channel == channel_) {
    ShowIntro();
  } else if (MayEnter(*channel)) {
    AnnounceMove(false);
    EnterChannel(*channel);
  }
}

// Also asks the user, if the channel is secured and they can enter it anyway.
bool ChatRoom::MayEnter(int channel) {
  RemoveUnusedLocks();
  if (!CanEnter(config_.channels[channel - 1])) {
    return false;
  }
  if (!File::Exists(LockFile(channel))) {
    return true;
  }
  if (!chatop() && !so()) {
    view_->Notice("|#1Channel is secured.  You cannot enter it.");
    return false;
  }
  auto sure = false;
  view_->Run(
      [&] {
        out_.outstr("|#9This channel is secured.  Are you |#1SURE|#9 you wish to enter? ");
        sure = in_.yesno();
      },
      false);
  return sure;
}

void ChatRoom::EnterChannel(int channel) {
  channel_ = channel;
  write_inst(channel_loc(channel), 0, INST_FLAGS_NONE);
  // A view that scrolls back has room for all of the history, but only shows the
  // end of it. So that goes first, or the user wouldn't see the rest of this.
  if (view_->scrolls_back()) {
    ShowHistory(config_.channels[channel - 1].history_lines);
  }
  // Before the user's name is sent there.
  ShowIrcNotice();
  AnnounceMove(true);
  const auto title = config_.channels[channel - 1].title();
  view_->SetTitle(OnIrc() ? StrCat(title, " (", irc_.irc_channel, " on IRC)") : title);
  view_->Notice("");
  ShowIntro();
  if (!view_->scrolls_back()) {
    ShowHistory(HISTORY_ON_JOINING);
  }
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
  if (view_->scrolls_back()) {
    view_->Notice("|#9Use PgUp and PgDn to see what was said here before.");
    return;
  }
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
    view_->Notice(fmt::format("|#9A security level of |#1{}|#9 is required to access this channel.",
                              channel.sl));
    view_->Notice(fmt::format("|#9Your security level is |#1{}|#9.", u.sl()));
    return false;
  }
  if (const auto ar = to_upper_case_char(channel.ar);
      ar >= 'A' && ar <= 'P' && !u.has_ar(1 << (ar - 'A'))) {
    view_->Notice(
        fmt::format("|#9The \"|#1{}|#9\" AR is required to access this chat channel.", ar));
    return false;
  }
  if (chatop()) {
    return true;
  }
  if (channel.sex != 'A' && u.gender() != channel.sex) {
    if (channel.sex == 'M') {
      view_->Notice("|#9Only |#1males|#9 are allowed in this channel.");
    } else if (channel.sex == 'F') {
      view_->Notice("|#9Only |#1females|#9 are allowed in this channel.");
    } else {
      view_->Notice("|#6The sysop has configured this channel improperly!");
    }
    return false;
  }
  if (u.age() < channel.min_age) {
    view_->Notice(
        fmt::format("|#9You must be |#1{}|#9 or older to enter this channel.", channel.min_age));
    return false;
  }
  if (u.age() > channel.max_age) {
    view_->Notice(
        fmt::format("|#9You must be |#1{}|#9 or younger to enter this channel.", channel.max_age));
    return false;
  }
  return true;
}

void ChatRoom::ListChannels() {
  const auto line_mode = disable_pause_.has_value();
  disable_pause_.reset();
  ScopeExit at_exit([this, line_mode] {
    // If they picked C (continue) at a pause, this turns pausing back on. It
    // must be before disable_pause_, or the next key they type would do it.
    in_.resetnsp();
    if (line_mode) {
      disable_pause_.emplace(out_);
    }
  });
  in_.resetnsp();
  for (auto channel = 1; channel <= size_int(config_.channels); channel++) {
    // They picked Q or N at a pause.
    if (in_.nsp() == -1) {
      break;
    }
    if (!config_.HasChannel(channel)) {
      continue;
    }
    out_.print("|#1{} |#7-|#9 {}\r\n", channel, config_.channels[channel - 1].title());
    const auto names = users_.NamesIn(channel);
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
  view_->Notice(fmt::format("|#7You are in {} with:", config_.channels[channel_ - 1].title()));
  const auto names = users_.NamesIn(channel_);
  view_->Notice(names.empty() ? "|#7You are the only one here." : format_names(names));
  if (const auto nicks = IrcNicks(); !nicks.empty()) {
    view_->Notice(nicks);
  }
  if (channel_ != 1 && File::Exists(LockFile(channel_))) {
    view_->Notice("|#7This channel is |#1secured|#7.");
  }
  view_->Notice("|#7Type /help for help.");
}

void ChatRoom::ShowIrcNotice() const {
  if (!OnIrc()) {
    return;
  }
  view_->Notice("");
  view_->Notice(fmt::format(
      "|#6This channel is linked to {} on IRC.  People there see your name and", irc_.irc_channel));
  view_->Notice("|#6what you say here, and may keep public logs of it.");
}

std::string ChatRoom::IrcNicks() const {
  if (!OnIrc()) {
    return {};
  }
  auto status = load_irc_bridge_status(*app_.config());
  if (!status.connected) {
    return "|#7The link to IRC is down.";
  }
  if (status.nicks.empty()) {
    return {};
  }
  if (const auto count = status.nicks.size(); count > MAX_IRC_NICKS_SHOWN) {
    status.nicks.resize(MAX_IRC_NICKS_SHOWN);
    status.nicks.push_back(fmt::format("{} more", count - MAX_IRC_NICKS_SHOWN));
  }
  return StrCat("|#7On IRC: ", format_names(status.nicks));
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
  for (auto channel = 2; channel <= size_int(config_.channels); channel++) {
    if (const auto fn = LockFile(channel); File::Exists(fn) && channel != channel_ &&
        !users_.Occupied(channel)) {
      File::Remove(fn);
    }
  }
}

// Invites someone to this channel. Asks for a node if args is empty.
void ChatRoom::Page(const std::string& args) {
  auto n = 0;
  if (!args.empty()) {
    const auto to = FindRecipient(args, 0);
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
        if (s.starts_with('Q')) {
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
  if (!users_.Visible(ir)) {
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
void ChatRoom::Whisper(const ChatUser& to, const std::string& text) {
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
    const auto to = FindRecipient(args, channel_);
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

std::optional<ChatRecipient> ChatRoom::FindRecipient(const std::string& text, int channel) const {
  auto to = users_.FindRecipient(text, channel);
  if (!to) {
    view_->Notice(to.error());
    return std::nullopt;
  }
  return *std::move(to);
}

} // namespace

void chat_room() {
  const IniFile ini(FilePath(a()->bbspath(), CHAT_INI), "CHAT");
  if (!ini.IsOpen()) {
    bout.outstr("|#6[CHAT] SECTION MISSING IN CHAT.INI - ALERT THE SYSOP IMMEDIATELY!\r\n");
    bout.pausescr();
    return;
  }
  ChatConfig config(ini);
  auto irc = load_irc_bridge_config(IniFile(ini.path(), "IRC"));
  if (irc.enabled && !config.HasChannel(irc.chat_channel)) {
    LOG(ERROR) << "chat.ini links chat channel " << irc.chat_channel
               << " to IRC, but that channel doesn't have a name.";
  }
  ChatRoom room(*a(), bout, bin, std::move(config), std::move(irc));
  room.Run();
}
