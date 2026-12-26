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
#include "bbs/bbs_event_handlers.h"
#include "bbs/bbs_helper.h"
#include "bbs/chat.h"
#include "bbs/chat_view.h"
#include "bbs/instmsg.h"
#include "common/common_events.h"
#include "common/input.h"
#include "common/output.h"
#include "core/datetime.h"
#include "core/eventbus.h"
#include "core/file.h"
#include "core/os.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "fmt/format.h"
#include "sdk/ansi/ansi.h"
#include "sdk/ansi/framebuffer.h"
#include "sdk/chat_line.h"
#include "sdk/filenames.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "sdk/irc_bridge.h"
#include "sdk/names.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include "gtest/gtest.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::ansi;
using namespace wwiv::strings;

// Drives chat_room() with typed lines, and checks what the caller sees and
// what the other nodes are sent.  This BBS session is node 42.
class ChatRoomTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    a()->config()->max_users(100);
    helper.config().raw_config().userreclen = sizeof(userrec);
    a()->config()->scratch_format("scratch%n");
    a()->init_status_and_instances_for_test();
    a()->init_users_for_test();
    helper.user()->set_name("ALICE");
    helper.user()->sl(50);
    helper.user()->gender('F');
    helper.user()->set_flag(User::chatLineMode);
    helper.user()->birthday_mdy(1, 2, 1980);
    helper.sess().effective_sl(50);

    // User numbers differ from node numbers on purpose.
    AddUser(11, "BOB JONES");
    AddUser(12, "BOB SMITH");
    AddUser(13, "CAROL");
    AddUser(14, "DAVE");
    AddNode(1, 11, INST_LOC_CH1);
    AddNode(2, 12, INST_LOC_CH1);
    AddNode(3, 13, INST_LOC_CH2);
    AddNode(4, 14, INST_LOC_MAIN);
  }

  void AddUser(int num, const std::string& name) {
    User u;
    u.set_name(name);
    ASSERT_TRUE(a()->users()->writeuser(u, num));
    a()->names()->Add(name, num);
  }

  void AddNode(int node, int user, int loc, int flags = INST_FLAGS_ONLINE) {
    instancerec ir{};
    ir.number = static_cast<int16_t>(node);
    ir.user = static_cast<int16_t>(user);
    ir.loc = static_cast<uint16_t>(loc);
    ir.flags = static_cast<uint16_t>(flags);
    ASSERT_TRUE(a()->instances().upsert(node, ir));
    std::filesystem::create_directories(a()->config()->scratch_dir(node));
  }

  // Lets this node get messages.
  void Listen() {
    const auto scratch = a()->config()->scratch_dir(42);
    std::filesystem::create_directories(scratch);
    helper.sess().dirs(Dirs(scratch, scratch, scratch, scratch, scratch));
    helper.sess().SetUserOnline(true);
    helper.sess().SetLogonTime();
    helper.user()->add_extratime(std::chrono::hours(1));
  }

  // Runs steps in chat, one each time that it waits for a key. They can
  // type more, or do what happens while the caller is typing.
  std::string ChatWithSteps(std::vector<std::function<void()>> steps) {
    // The bus can't remove a handler, so this one stays, but does nothing.
    static std::function<void()> on_idle;
    static const auto added = [] {
      bus().add_handler<GiveupTimeslices>([] {
        if (on_idle) {
          on_idle();
        }
      });
      return true;
    }();
    EXPECT_TRUE(added);
    helper.user()->set_flag(User::flag_ansi);
    Listen();
    WriteIni();
    size_t next = 0;
    on_idle = [&] {
      if (next < steps.size()) {
        steps[next++]();
      }
    };
    steps.push_back([this] { Type("x\r"); });
    chat_room();
    on_idle = {};
    bout.flush();
    return stripcolors(helper.io()->captured());
  }

  void Type(const std::string& keys) { helper.io()->push_local_keys(keys); }

  static void GetWhisper(int from_node, int from_user, const std::string& from) {
    ASSERT_TRUE(send_chat_line_to_node(
        *a()->config(), 42,
        {chat_line_type_t::whisper, daten_t_now(), from, chat_source_t::local, "psst"}, from_user,
        from_node));
    GetMessages();
  }

  static void GetMessages() {
    const auto saved = setiia(std::chrono::milliseconds(1));
    // It does nothing if it's less than that since the last time.
    wwiv::os::sleep_for(std::chrono::milliseconds(5));
    process_inst_msgs();
    setiia(saved);
  }

  void WriteIni() {
    std::string ini = "[CHAT]\r\nCHATOP_SL = 255\r\nCH_PROMPT = 0\r\n";
    for (auto c = 1; c <= 10; c++) {
      ini += StrCat("CH", c, "A = Channel ", c, "\r\n");
      ini += StrCat("CH", c, "B = ", c == 9 ? 100 : 10, "\r\n");
      ini += StrCat("CH", c, "C = ", c == 8 ? "B" : "0", "\r\n");
      ini += StrCat("CH", c, "D = ", c == 7 ? "M" : "A", "\r\n");
      ini += StrCat("CH", c, "E = ", c == 6 ? 100 : 0, "\r\n");
      ini += StrCat("CH", c, "F = ", c == 5 ? 20 : 127, "\r\n");
    }
    ini += actions_;
    ini += irc_;
    TextFile f(FilePath(a()->bbspath(), CHAT_INI), "wb");
    f.Write(ini);
  }

  // Types each of lines followed by ENTER, then leaves the chatroom.
  // Returns what the caller saw.
  std::string Chat(const std::vector<std::string>& lines) {
    WriteIni();
    std::string keys;
    for (const auto& line : lines) {
      keys += StrCat(line, "\r");
    }
    helper.io()->push_local_keys(StrCat(keys, "x\r"));
    chat_room();
    bout.flush();
    return stripcolors(helper.io()->captured());
  }

  // The lines sent to node since the last call, without the ones for entering
  // and leaving.
  std::vector<std::string> Sent(int node) {
    std::vector<std::string> r;
    for (const auto& m : read_all_instance_messages(*a()->config(), node)) {
      if (m.message_type != instance_message_type_t::chat) {
        r.push_back(m.message);
        continue;
      }
      const auto line = chat_line_from_json(m.message).value();
      EXPECT_EQ("Alice", line.from);
      EXPECT_EQ(42, m.from_instance);
      switch (line.type) {
      case chat_line_type_t::message:
        r.push_back(StrCat("<", line.from, "> ", line.text));
        break;
      case chat_line_type_t::whisper:
        r.push_back(StrCat("[", line.from, "] ", line.text));
        break;
      default:
        if (line.text != "Alice joined" && line.text != "Alice left") {
          r.push_back(StrCat("* ", line.text));
        }
      }
    }
    return r;
  }

  static bool Has(const std::string& out, const std::string& text) {
    return out.find(text) != std::string::npos;
  }

  // Links channel to IRC, with the bridge connected.
  void LinkToIrc(int channel) {
    irc_ = StrCat("[IRC]\r\nENABLED = Y\r\nCHAT_CHANNEL = ", channel,
                  "\r\nCHANNEL = #wwiv\r\n");
    ASSERT_TRUE(save_irc_bridge_status(*a()->config(), {true, daten_t_now(), {"rob", "a|@N"}}));
  }

  // What was left for the bridge since the last call.
  static std::vector<std::string> SentToIrc() {
    std::vector<std::string> out;
    for (const auto& line : read_lines_for_irc(*a()->config())) {
      out.push_back(line.prefix + line.text);
    }
    return out;
  }

  static std::filesystem::path LockFile(int channel) {
    return FilePath(a()->bbspath(), StrCat("CHANNEL.", channel));
  }

  static void Lock(int channel) {
    TextFile f(LockFile(channel), "wt");
    f.Write("CAROL");
  }

  typedef std::vector<std::string> Lines;

  // Sorted by word, as in the chat.ini WWIV ships.
  std::string actions_{"NUM_ACTIONS = 3\r\n"
                       "1A = 1\r\n1B = HUG\r\n1C = You hug.\r\n"
                       "1D = %s hugs you.\r\n1E = %s hugs %s.\r\n"
                       "2A = 0\r\n2B = SMILE\r\n2C = You smile.\r\n"
                       "2D = %s smiles at you.\r\n2E = %s smiles at %s.\r\n2F = %s smiles.\r\n"
                       "3A = 0\r\n3B = WAVE\r\n3C = You wave.\r\n"
                       "3D = %s waves at you.\r\n3E = %s waves at %s.\r\n3F = %s waves.\r\n"};
  std::string irc_;
  BbsHelper helper;
};

TEST_F(ChatRoomTest, NoIniFile) {
  // For the pause.
  helper.io()->push_local_keys("\r");
  chat_room();
  EXPECT_TRUE(Sent(1).empty());
}

TEST_F(ChatRoomTest, Talk_GoesToTheChannel) {
  const auto out = Chat({"hello there"});
  EXPECT_TRUE(Has(out, "You are in Channel 1")) << out;
  EXPECT_TRUE(Has(out, "Exiting Chatroom")) << out;
  const Lines expected{"<Alice> hello there"};
  EXPECT_EQ(expected, Sent(1));
  EXPECT_EQ(expected, Sent(2));
  EXPECT_TRUE(Sent(3).empty());
  EXPECT_TRUE(Sent(4).empty());
}

TEST_F(ChatRoomTest, Talk_IsShownInTheConversation) {
  helper.user()->set_flag(User::flag_ansi);
  const auto out = Chat({"hello there"});
  EXPECT_TRUE(Has(out, "<Alice> hello there")) << out;
}

// What they typed is still on the screen.
TEST_F(ChatRoomTest, Talk_NoAnsi_IsNotShownTwice) {
  helper.user()->clear_flag(User::flag_ansi);
  const auto out = Chat({"hello there"});
  EXPECT_TRUE(Has(out, "> hello there")) << out;
  EXPECT_FALSE(Has(out, "<Alice> hello there")) << out;
}

TEST_F(ChatRoomTest, ArrivingAndLeaving_AreAnnounced) {
  Chat({});
  const auto m = read_all_instance_messages(*a()->config(), 1);
  ASSERT_EQ(2u, m.size());
  EXPECT_EQ("Alice joined", chat_line_from_json(m[0].message)->text);
  EXPECT_EQ("Alice left", chat_line_from_json(m[1].message)->text);
}

TEST_F(ChatRoomTest, UnknownCommand_SendsNothing) {
  const auto out = Chat({"/jion 2", "/bob jones psst", "/"});
  EXPECT_TRUE(Has(out, "There is no command /jion.")) << out;
  EXPECT_TRUE(Has(out, "There is no command /bob.")) << out;
  EXPECT_TRUE(Sent(1).empty());
}

TEST_F(ChatRoomTest, Quit) {
  Chat({"/quit", "hello"});
  EXPECT_TRUE(Sent(1).empty());
}

TEST_F(ChatRoomTest, Action_NoRecipient) {
  const auto out = Chat({"/smile"});
  EXPECT_TRUE(Has(out, "* Alice smiles.")) << out;
  EXPECT_TRUE(Has(out, "You smile.")) << out;
  EXPECT_EQ(Lines{"* Alice smiles."}, Sent(1));
  EXPECT_EQ(Lines{"* Alice smiles."}, Sent(2));
}

// Everyone sees the same line.
TEST_F(ChatRoomTest, Action_WithRecipient) {
  Chat({"/HUG 1"});
  EXPECT_EQ(Lines{"* Alice hugs Bob Jones."}, Sent(1));
  EXPECT_EQ(Lines{"* Alice hugs Bob Jones."}, Sent(2));
  EXPECT_TRUE(Sent(3).empty());
}

TEST_F(ChatRoomTest, Action_RecipientRequired) {
  const auto out = Chat({"/hug"});
  EXPECT_TRUE(Has(out, "Say who it's for, like: /hug Rob")) << out;
  EXPECT_TRUE(Sent(1).empty());
}

TEST_F(ChatRoomTest, Action_RecipientNotInThisChannel) {
  const auto out = Chat({"/hug 3"});
  EXPECT_TRUE(Has(out, "That user is not in this chat channel")) << out;
  EXPECT_TRUE(Sent(1).empty());
}

TEST_F(ChatRoomTest, Action_Help) {
  const auto out = Chat({"/wave ?"});
  EXPECT_TRUE(Has(out, "Word: WAVE")) << out;
  EXPECT_TRUE(Has(out, "[USER] waves at [RECIPIENT].")) << out;
  EXPECT_TRUE(Has(out, "does not require a recipient")) << out;
  EXPECT_TRUE(Sent(1).empty());
}

// The first word of a line used to be enough.
TEST_F(ChatRoomTest, Action_WithoutSlash_IsJustTalk) {
  Chat({"smile", "wave to them"});
  EXPECT_EQ((Lines{"<Alice> smile", "<Alice> wave to them"}), Sent(1));
}

TEST_F(ChatRoomTest, Me) {
  Chat({"/me does a dance", "/me"});
  EXPECT_EQ(Lines{"* Alice does a dance"}, Sent(1));
}

TEST_F(ChatRoomTest, ListActions) {
  const auto out = Chat({"/actions"});
  EXPECT_TRUE(Has(out, "/hug            /smile          /wave")) << out;
}

TEST_F(ChatRoomTest, Msg_ByNodeNumber) {
  const auto out = Chat({"/msg 1 psst"});
  EXPECT_TRUE(Has(out, "[to Bob Jones] psst")) << out;
  EXPECT_EQ(Lines{"[Alice] psst"}, Sent(1));
  EXPECT_TRUE(Sent(2).empty());
}

TEST_F(ChatRoomTest, Msg_PrivateUntilTurnedOff) {
  const auto out = Chat({"/msg bob s", "one", "two", "/msg", "three"});
  EXPECT_TRUE(Has(out, "Only Bob Smith sees what you type now.")) << out;
  EXPECT_TRUE(Has(out, "[to Bob Smith] one")) << out;
  EXPECT_EQ((Lines{"[Alice] one", "[Alice] two", "<Alice> three"}), Sent(2));
  EXPECT_EQ(Lines{"<Alice> three"}, Sent(1));
}

// The next line may have been typed before they saw that Bob left.
TEST_F(ChatRoomTest, Msg_PrivateStaysPrivateWhenTheyLeave) {
  LinkToIrc(1);
  const auto out =
      ChatWithSteps({[&] { Type("/msg bob s\r"); }, [&] { AddNode(2, 0, INST_LOC_WFC, 0); },
                     [&] { Type("secret one\rsecret two\r/msg\rhello\r"); }});
  EXPECT_TRUE(Has(out, "Bob Smith is no longer online")) << out;
  EXPECT_EQ(Lines{"<Alice> hello"}, Sent(1));
  EXPECT_TRUE(Sent(2).empty());
  EXPECT_EQ((Lines{"* Alice joined", "<Alice> hello", "* Alice left"}), SentToIrc());
}

// The whole channel sees these.
TEST_F(ChatRoomTest, Msg_NoActionsWhilePrivate) {
  LinkToIrc(1);
  const auto out = Chat({"/msg bob s", "/me secret", "/hug 1", "/smile", "/msg", "/me waves"});
  EXPECT_TRUE(Has(out, "The whole channel would see that")) << out;
  EXPECT_EQ(Lines{"* Alice waves"}, Sent(1));
  EXPECT_EQ((Lines{"* Alice joined", "* Alice waves", "* Alice left"}), SentToIrc());
}

TEST_F(ChatRoomTest, Msg_NoName) {
  const auto out = Chat({"/msg"});
  EXPECT_TRUE(Has(out, "Say who it's for")) << out;
}

TEST_F(ChatRoomTest, Reply) {
  Listen();
  ASSERT_TRUE(send_chat_line_to_node(
      *a()->config(), 42,
      {chat_line_type_t::whisper, daten_t_now(), "Carol", chat_source_t::local, "psst"}, 13, 3));
  const auto out = Chat({"/reply what?"});
  EXPECT_TRUE(Has(out, "[from Carol] psst")) << out;
  EXPECT_TRUE(Has(out, "[to Carol] what?")) << out;
  EXPECT_EQ(Lines{"[Alice] what?"}, Sent(3));
}

// Node 3 has another user than the one who sent it.
TEST_F(ChatRoomTest, Reply_SomeoneElseIsOnThatNodeNow) {
  Listen();
  ASSERT_TRUE(send_chat_line_to_node(
      *a()->config(), 42,
      {chat_line_type_t::whisper, daten_t_now(), "Dave", chat_source_t::local, "psst"}, 14, 3));
  const auto out = Chat({"/reply secret"});
  EXPECT_TRUE(Has(out, "Dave is no longer online")) << out;
  EXPECT_TRUE(Sent(3).empty());
  EXPECT_TRUE(Sent(1).empty());
}

// They may be answering Carol.
TEST_F(ChatRoomTest, Reply_SomeoneElseWroteWhileTyping) {
  const auto out = ChatWithSteps({[&] { GetWhisper(3, 13, "Carol"); }, [&] { Type("/reply for "); },
                                  [&] { GetWhisper(1, 11, "Bob Jones"); }, [&] { Type("carol\r"); },
                                  [&] { Type("/reply hi bob\r"); }});
  EXPECT_TRUE(Has(out, "Bob Jones sent you a private message while you were typing")) << out;
  EXPECT_EQ(Lines{"[Alice] hi bob"}, Sent(1));
  EXPECT_TRUE(Sent(3).empty());
}

TEST_F(ChatRoomTest, Reply_SomeoneElseWroteBeforeTyping) {
  ChatWithSteps({[&] { GetWhisper(3, 13, "Carol"); }, [&] { GetWhisper(1, 11, "Bob Jones"); },
                 [&] { Type("/reply hi bob\r"); }});
  EXPECT_EQ(Lines{"[Alice] hi bob"}, Sent(1));
}

TEST_F(ChatRoomTest, Reply_SamePersonWroteWhileTyping) {
  ChatWithSteps({[&] { GetWhisper(3, 13, "Carol"); }, [&] { Type("/reply for "); },
                 [&] { GetWhisper(3, 13, "Carol"); }, [&] { Type("carol\r"); }});
  EXPECT_EQ(Lines{"[Alice] for carol"}, Sent(3));
}

// Logging on sends the same kind of message.
TEST_F(ChatRoomTest, Reply_IgnoresMessagesFromOutsideOfChat) {
  const auto out =
      ChatWithSteps({[&] { GetWhisper(3, 13, "Carol"); },
                     [&] {
                       send_instance_string(*a()->config(), instance_message_type_t::user, 42, 14,
                                            4, "DAVE Just logged on!");
                       GetMessages();
                     },
                     [&] { Type("/reply for carol\r"); }});
  EXPECT_TRUE(Has(out, "Dave #14 (4)> DAVE Just logged on!")) << out;
  EXPECT_FALSE(Has(out, "[from Dave]")) << out;
  EXPECT_EQ(Lines{"[Alice] for carol"}, Sent(3));
  EXPECT_TRUE(Sent(4).empty());
}

TEST_F(ChatRoomTest, Reply_NobodyWrote) {
  const auto out = Chat({"/reply hi"});
  EXPECT_TRUE(Has(out, "Nobody has sent you a private message.")) << out;
}

TEST_F(ChatRoomTest, Join) {
  const auto out = Chat({"/join 2", "hi"});
  EXPECT_TRUE(Has(out, "You are in Channel 2")) << out;
  EXPECT_EQ(Lines{"<Alice> hi"}, Sent(3));
  EXPECT_TRUE(Sent(1).empty());
}

TEST_F(ChatRoomTest, Join_ByName) {
  const auto out = Chat({"/join channel 2", "hi"});
  EXPECT_TRUE(Has(out, "You are in Channel 2")) << out;
  EXPECT_EQ(Lines{"<Alice> hi"}, Sent(3));
}

TEST_F(ChatRoomTest, Join_NoSuchChannel) {
  // More than one starts with "chan".
  const auto out = Chat({"/join chan", "/join 11", "hi"});
  EXPECT_TRUE(Has(out, "There is no channel chan.")) << out;
  EXPECT_TRUE(Has(out, "There is no channel 11.")) << out;
  EXPECT_EQ(Lines{"<Alice> hi"}, Sent(1));
}

TEST_F(ChatRoomTest, Join_AsksForAChannel) {
  Chat({"/join", "2", "hi"});
  EXPECT_EQ(Lines{"<Alice> hi"}, Sent(3));
}

TEST_F(ChatRoomTest, Join_Requirements) {
  EXPECT_TRUE(Has(Chat({"/join 9"}), "A security level of 100"));
  EXPECT_TRUE(Has(Chat({"/join 8"}), "The \"B\" AR is required"));
  EXPECT_TRUE(Has(Chat({"/join 7"}), "Only males are allowed"));
  EXPECT_TRUE(Has(Chat({"/join 6"}), "You must be 100 or older"));
  EXPECT_TRUE(Has(Chat({"/join 5"}), "You must be 20 or younger"));
}

TEST_F(ChatRoomTest, SecuredChannel_KeepsOthersOut) {
  Lock(2);
  const auto out = Chat({"/list", "/join 2"});
  EXPECT_TRUE(Has(out, "[SECURED]")) << out;
  EXPECT_TRUE(Has(out, "Channel is secured.  You cannot enter it.")) << out;
  EXPECT_TRUE(File::Exists(LockFile(2)));
}

TEST_F(ChatRoomTest, LockAndUnlock) {
  Chat({"/join 2", "/lock"});
  EXPECT_TRUE(File::Exists(LockFile(2)));
  EXPECT_EQ(Lines{"* Alice secured the channel"}, Sent(3));
  Chat({"/lock"});
  EXPECT_FALSE(File::Exists(LockFile(1)));
  File::Remove(LockFile(2));
  Chat({"/join 2", "/lock", "/unlock"});
  EXPECT_FALSE(File::Exists(LockFile(2)));
}

TEST_F(ChatRoomTest, Page) {
  AddNode(4, 14, INST_LOC_MAIN, INST_FLAGS_ONLINE | INST_FLAGS_MSG_AVAIL);
  const auto out = Chat({"/page dave", "/page", "4"});
  EXPECT_TRUE(Has(out, "Page sent")) << out;
  const auto sent = Sent(4);
  ASSERT_EQ(2u, sent.size());
  EXPECT_TRUE(Has(sent.front(), "ALICE is paging you from Chatroom channel 1"));
}

// The user on node N was shown as user #N.
TEST_F(ChatRoomTest, Intro_ShowsWhoIsInTheChannel) {
  const auto out = Chat({});
  EXPECT_TRUE(Has(out, "Bob Jones and Bob Smith")) << out;
}

TEST_F(ChatRoomTest, List_ShowsWhoIsInEach) {
  const auto out = Chat({"/list"});
  EXPECT_TRUE(Has(out, "Users in channel: Carol")) << out;
}

TEST_F(ChatRoomTest, Msg_StartOfAName) {
  Chat({"/msg bob smith one", "/msg bob s two", "/msg car hi there"});
  EXPECT_TRUE(Sent(1).empty());
  EXPECT_EQ((Lines{"[Alice] one", "[Alice] two"}), Sent(2));
  EXPECT_EQ(Lines{"[Alice] hi there"}, Sent(3));
}

TEST_F(ChatRoomTest, Msg_AmbiguousName) {
  const auto out = Chat({"/msg bob psst"});
  EXPECT_TRUE(Has(out, "More than one user matches that name: Bob Jones and Bob Smith")) << out;
  EXPECT_TRUE(Sent(1).empty());
  EXPECT_TRUE(Sent(2).empty());
}

// Only one BOB is online in these, so BOB is enough to match.
TEST_F(ChatRoomTest, Msg_FullNameOfTheOnlyMatch) {
  AddNode(2, 0, INST_LOC_WFC, 0);
  Chat({"/msg bob  jones hi", "/msg bob hi there"});
  EXPECT_EQ((Lines{"[Alice] hi", "[Alice] hi there"}), Sent(1));
}

TEST_F(ChatRoomTest, Msg_SomeoneOffline_DoesNotGoToAnother) {
  AddNode(2, 0, INST_LOC_WFC, 0);
  const auto out = Chat({"/msg bob smith secret"});
  EXPECT_TRUE(Has(out, "That user is not online")) << out;
  EXPECT_TRUE(Sent(1).empty());
}

TEST_F(ChatRoomTest, Msg_NameThatStartsAnotherName) {
  AddUser(15, "BOB");
  AddNode(4, 15, INST_LOC_CH1);
  Chat({"/msg bob smith one", "/msg bob two"});
  EXPECT_EQ(Lines{"[Alice] one"}, Sent(2));
  EXPECT_EQ(Lines{"[Alice] two"}, Sent(4));
  EXPECT_TRUE(Sent(1).empty());
}

TEST_F(ChatRoomTest, Msg_OutsideOfChat_IsJustTheText) {
  Chat({"/msg dave hi there"});
  EXPECT_EQ(Lines{"hi there"}, Sent(4));
}

TEST_F(ChatRoomTest, Msg_InvisibleUser_LooksOffline) {
  AddNode(4, 14, INST_LOC_MAIN, INST_FLAGS_ONLINE | INST_FLAGS_INVIS);
  const auto out = Chat({"/msg dave hi", "/msg 4 hi"});
  EXPECT_TRUE(Has(out, "That user is not online")) << out;
  EXPECT_TRUE(Has(out, "There is no user on instance 4")) << out;
  EXPECT_TRUE(Sent(4).empty());
}

// The lock file was never removed, since the name to look for was wrong.
TEST_F(ChatRoomTest, SecuredChannel_EmptyOne_IsUnsecured) {
  Lock(3);
  const auto out = Chat({"/join 3"});
  EXPECT_TRUE(Has(out, "You are in Channel 3")) << out;
  EXPECT_FALSE(File::Exists(LockFile(3)));
}

TEST_F(ChatRoomTest, SecuredChannel_WithInvisibleUser_StaysSecured) {
  Lock(2);
  AddNode(3, 13, INST_LOC_CH2, INST_FLAGS_ONLINE | INST_FLAGS_INVIS);
  const auto out = Chat({"/join 2"});
  EXPECT_TRUE(Has(out, "Channel is secured.  You cannot enter it.")) << out;
  EXPECT_TRUE(File::Exists(LockFile(2)));
}

// The search for an action read past the end of the list.
TEST_F(ChatRoomTest, NoActions) {
  actions_ = "NUM_ACTIONS = 0\r\n";
  Chat({"hello", "/actions", "/wave"});
  EXPECT_EQ(Lines{"<Alice> hello"}, Sent(1));
}

// These overflowed fixed buffers.
TEST_F(ChatRoomTest, LongText) {
  const std::string word(200, 'w');
  actions_ = StrCat("NUM_ACTIONS = 1\r\n1A = 0\r\n1B = SOMERSAULTING\r\n1C = ", word,
                    "\r\n1F = %s ", word, "\r\n");
  Chat({word, "/somersaulting"});
  EXPECT_EQ((Lines{StrCat("<Alice> ", word), StrCat("* Alice ", word)}), Sent(1));
}

// Actions were found with a binary search, though nothing says chat.ini has to be sorted.
TEST_F(ChatRoomTest, Actions_NotSorted) {
  actions_ = "NUM_ACTIONS = 3\r\n"
             "1A = 0\r\n1B = WAVE\r\n1F = %s waves.\r\n"
             "2A = 0\r\n2B = HUG\r\n2F = %s hugs.\r\n"
             "3A = 0\r\n3B = SMILE\r\n3F = %s smiles.\r\n";
  Chat({"/wave", "/hug", "/smile"});
  EXPECT_EQ((Lines{"* Alice waves.", "* Alice hugs.", "* Alice smiles."}), Sent(1));
}

// The text of an action was used as a printf format.
TEST_F(ChatRoomTest, Action_OtherPercentSigns) {
  actions_ = "NUM_ACTIONS = 1\r\n1A = 0\r\n1B = AGREE\r\n1F = %s agrees 100% %s%n\r\n";
  Chat({"/agree"});
  EXPECT_EQ(Lines{"* Alice agrees 100% %n"}, Sent(1));
}

TEST_F(ChatRoomTest, History_IsShownWhenEntering) {
  helper.user()->set_flag(User::flag_ansi);
  Chat({"one", "/me waves", "/msg 1 secret", "/join 2", "elsewhere"});
  const auto out = Chat({});
  EXPECT_TRUE(Has(out, "<Alice> one")) << out;
  EXPECT_TRUE(Has(out, "* Alice waves")) << out;
  EXPECT_FALSE(Has(out, "secret")) << out;
  EXPECT_FALSE(Has(out, "elsewhere")) << out;
  EXPECT_FALSE(Has(out, "joined")) << out;
}

TEST_F(ChatRoomTest, History_Command) {
  for (auto i = 10; i < 40; i++) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, 1, "Rob", chat_source_t::local, StrCat("line", i)},
                   200);
  }
  auto out = Chat({});
  EXPECT_FALSE(Has(out, "line29")) << out;
  EXPECT_TRUE(Has(out, "line30")) << out;
  out = Chat({"/history 20"});
  EXPECT_FALSE(Has(out, "line19")) << out;
  EXPECT_TRUE(Has(out, "line20")) << out;
  for (const auto* args : {"x", "0", "-1"}) {
    EXPECT_TRUE(Has(Chat({StrCat("/history ", args)}), "Say how many lines")) << args;
  }
  EXPECT_TRUE(Has(Chat({"/join 2", "/history"}), "Nothing has been said here yet"));
}

TEST_F(ChatRoomTest, History_Off) {
  // Still in the [CHAT] section.
  actions_ += "HISTORY_LINES = 0\r\n";
  const auto out = Chat({"hello", "/history"});
  EXPECT_TRUE(Has(out, "This channel doesn't keep a history")) << out;
  EXPECT_FALSE(Has(out, "Nothing has been said here yet")) << out;
}

TEST_F(ChatRoomTest, History_ShowsTheDate) {
  const auto send = [](daten_t when, const std::string& text) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, when, "Rob", chat_source_t::local, text}, 200);
  };
  const auto old = date_to_daten("03/04/20");
  send(old, "one");
  send(old, "two");
  send(daten_t_now(), "three");
  const auto out = Chat({});
  const auto date = out.find("03/04/2020");
  ASSERT_NE(std::string::npos, date) << out;
  EXPECT_LT(date, out.find("<Rob> one")) << out;
  EXPECT_EQ(std::string::npos, out.find("03/04/2020", date + 1)) << out;
  const auto today = out.find(DateTime::now().to_string("%m/%d/%Y"));
  EXPECT_LT(out.find("<Rob> two"), today) << out;
  EXPECT_LT(today, out.find("<Rob> three")) << out;
}

// It would take a key from what the caller types, and be drawn after each line.
TEST_F(ChatRoomTest, History_DoesNotPause) {
  helper.user()->set_flag(User::flag_ansi | User::pauseOnPage);
  helper.sess().num_screen_lines(15);
  for (auto day = 1; day <= 10; day++) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, date_to_daten(fmt::format("03/{:02}/20", day)),
                    "Rob", chat_source_t::local, "hi"},
                   200);
  }
  const auto out = Chat({"first words"});
  EXPECT_FALSE(Has(out, "More?")) << out;
  EXPECT_TRUE(Has(out, "<Alice> first words")) << out;
}

// It was sent after Alice entered, but before the history was read.
TEST_F(ChatRoomTest, History_LineIsNotShownTwice) {
  Listen();
  const chat_line_t line{chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local,
                         "only once"};
  ASSERT_TRUE(send_chat_line_to_node(*a()->config(), 42, line, 13, 3));
  send_chat_line(*a()->config(), 1, line, 200);
  const auto out = Chat({"hi"});
  const auto first = out.find("only once");
  ASSERT_NE(std::string::npos, first) << out;
  EXPECT_EQ(std::string::npos, out.find("only once", first + 1)) << out;
}

TEST_F(ChatRoomTest, Messages_FromOutsideOfChat) {
  Listen();
  ASSERT_TRUE(send_instance_string(*a()->config(), instance_message_type_t::user, 42, 14, 4, "yo"));
  ASSERT_TRUE(
      send_instance_string(*a()->config(), instance_message_type_t::system, 42, 14, 4, "bye"));
  const auto out = Chat({"hi"});
  EXPECT_TRUE(Has(out, "Dave #14 (4)> yo")) << out;
  EXPECT_TRUE(Has(out, "[SYSTEM ANNOUNCEMENT] bye")) << out;
}

TEST(ChatViewTest, Format) {
  User u{};
  u.set_flag(User::twentyFourHourClock);
  chat_line_t line{chat_line_type_t::message, daten_t_now(), "Rob", chat_source_t::local, "hi"};
  const auto show = [&] { return stripcolors(format_chat_line(line, u)).substr(6); };
  EXPECT_EQ("<Rob> hi", show());
  line.type = chat_line_type_t::whisper;
  EXPECT_EQ("[from Rob] hi", show());
  line.source = chat_source_t::irc;
  line.type = chat_line_type_t::message;
  EXPECT_EQ("<Rob@irc> hi", show());
  line.type = chat_line_type_t::action;
  line.text = "Rob waves";
  EXPECT_EQ("* Rob@irc waves", show());
  line.text = "There goes Rob";
  EXPECT_EQ("* There goes Rob", show());
}

// Channels linked to IRC.

TEST_F(ChatRoomTest, Irc_NotLinked) {
  const auto out = Chat({"hello"});
  EXPECT_EQ(std::string::npos, out.find("IRC")) << out;
  EXPECT_TRUE(SentToIrc().empty());
}

TEST_F(ChatRoomTest, Irc_NoticeAndNicks) {
  LinkToIrc(1);
  const auto out = Chat({});
  EXPECT_NE(std::string::npos, out.find("This channel is linked to #wwiv on IRC.")) << out;
  EXPECT_NE(std::string::npos, out.find("On IRC: rob and a\xB3@N")) << out;
}

TEST_F(ChatRoomTest, Irc_WhatIsSent) {
  LinkToIrc(1);
  Chat({"|#2hi", "/me purrs", "/smile", "/hug 1"});
  const Lines expected{"* Alice joined",          "<Alice> hi",  "* Alice purrs", "* Alice smiles.",
                       "* Alice hugs Bob Jones.", "* Alice left"};
  EXPECT_EQ(expected, SentToIrc());
  EXPECT_EQ("<Alice> |#2hi", Sent(1).front());
}

TEST_F(ChatRoomTest, Irc_WhispersStayHere) {
  LinkToIrc(1);
  Chat({"/msg 1 psst"});
  EXPECT_EQ((Lines{"* Alice joined", "* Alice left"}), SentToIrc());
}

TEST_F(ChatRoomTest, Irc_OtherChannelsStayHere) {
  LinkToIrc(2);
  const auto out = Chat({"hi"});
  EXPECT_EQ(std::string::npos, out.find("IRC")) << out;
  EXPECT_TRUE(SentToIrc().empty());
}

TEST_F(ChatRoomTest, Irc_SecuredChannelStaysHere) {
  LinkToIrc(2);
  Chat({"/join 2", "one", "/lock", "two", "/unlock", "three"});
  EXPECT_EQ((Lines{"* Alice joined", "<Alice> one", "<Alice> three", "* Alice left"}), SentToIrc());
}

TEST_F(ChatRoomTest, Irc_LinkIsDown) {
  LinkToIrc(1);
  ASSERT_TRUE(save_irc_bridge_status(*a()->config(), {}));
  const auto out = Chat({"hi"});
  EXPECT_NE(std::string::npos, out.find("The link to IRC is down.")) << out;
  EXPECT_TRUE(SentToIrc().empty());
}

TEST(WrapChatLineTest, Wraps) {
  typedef std::vector<std::string> Rows;
  EXPECT_EQ(Rows{""}, wrap_chat_line("", 10));
  EXPECT_EQ(Rows{"0123456789"}, wrap_chat_line("0123456789", 10));
  EXPECT_EQ((Rows{"one two", "three"}), wrap_chat_line("one two three", 10));
  EXPECT_EQ((Rows{"one two", "three"}), wrap_chat_line("one two three", 7));
  EXPECT_EQ((Rows{"0123456789", "ab"}), wrap_chat_line("0123456789ab", 10));
  EXPECT_EQ((Rows{"a", "0123456789", "b"}), wrap_chat_line("a 0123456789b", 10));
}

TEST(WrapChatLineTest, Colors) {
  typedef std::vector<std::string> Rows;
  EXPECT_EQ(Rows{"|#1one|17|15 two"}, wrap_chat_line("|#1one|17|15 two", 7));
  EXPECT_EQ((Rows{"|#1one|12", "|#1|12two"}), wrap_chat_line("|#1one|12 two", 5));
  EXPECT_EQ((Rows{"|12one", "|12t|#2wo", "|#2three"}), wrap_chat_line("|12one t|#2wo three", 5));
  EXPECT_EQ((Rows{"\x03"
                  "1on",
                  "\x03"
                  "1e"}),
            wrap_chat_line("\x03"
                           "1one",
                           2));
  // These aren't colors.
  EXPECT_EQ((Rows{"|x", "||"}), wrap_chat_line("|x||", 2));
}

// The full-screen view, on an 80x24 screen: row 1 is the header, 3 to 21 the
// conversation, 22 the bar with the status, and 23 and 24 are for typing.
class FullScreenChatTest : public ChatRoomTest {
protected:
  void SetUp() override {
    ChatRoomTest::SetUp();
    helper.user()->clear_flag(User::chatLineMode);
    helper.user()->screen_width(80);
    helper.user()->screen_lines(25);
    helper.sess().num_screen_lines(25);
  }

  // What's on the caller's screen now.
  std::vector<std::string> Screen() {
    bout.flush();
    raw_ += helper.io()->rcaptured();
    FrameBuffer fb(80);
    Ansi ansi(&fb, {}, 0x07);
    ansi.write(raw_);
    ansi.close();
    std::vector<std::string> rows;
    for (auto i = 0; i < 24; i++) {
      auto text = i < fb.rows() ? fb.row_as_text(i) : "";
      std::replace(text.begin(), text.end(), '\0', ' ');
      rows.push_back(StringTrimEnd(text));
    }
    return rows;
  }

  // Types keys, and saves the screen afterwards.
  void Step(const std::string& keys) {
    steps_.push_back([this, keys] { Type(keys); });
    Snapshot();
  }
  // The same for keys like the arrows, which only a remote caller can type here.
  void RemoteStep(const std::string& keys) {
    steps_.push_back([this, keys] {
      a()->sess().incom(true);
      a()->sess().ok_modem_stuff(true);
      helper.io()->push_remote_keys(keys);
    });
    Snapshot();
  }
  void Snapshot() {
    steps_.push_back([this] { screens_.push_back(Screen()); });
  }

  static void Receive(const std::string& text) {
    send_chat_line_to_node(
        *a()->config(), 42,
        {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local, text}, 13, 3);
    GetMessages();
  }

  // The rows of the screen as one string.
  static std::string All(const std::vector<std::string>& rows) {
    std::string s;
    for (const auto& row : rows) {
      s += StrCat(row, "\n");
    }
    return s;
  }

  std::vector<std::function<void()>> steps_;
  std::vector<std::vector<std::string>> screens_;
  std::string raw_;
};

TEST_F(FullScreenChatTest, Layout) {
  Step("");
  Step("hello there\r");
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  const auto& s = screens_[0];
  EXPECT_TRUE(s[0].starts_with("Channel 1")) << All(s);
  EXPECT_TRUE(s[0].ends_with("/help for help")) << All(s);
  EXPECT_TRUE(Has(s[3], "You are in Channel 1")) << All(s);
  EXPECT_EQ(">", s[22]) << All(s);
  EXPECT_TRUE(Has(screens_[1][6], "<Alice> hello there")) << All(screens_[1]);
  EXPECT_EQ(">", screens_[1][22]) << All(screens_[1]);
  // It's gone once they leave.
  EXPECT_FALSE(Has(All(Screen()), "hello there")) << All(Screen());
  EXPECT_TRUE(Has(All(Screen()), "Exiting Chatroom")) << All(Screen());
}

TEST_F(FullScreenChatTest, MessageWhileTyping) {
  Step("half");
  steps_.push_back([] { Receive("hi all"); });
  Step(" done");
  Step("\r");
  ChatWithSteps(steps_);
  ASSERT_EQ(3u, screens_.size());
  EXPECT_EQ("> half", screens_[0][22]) << All(screens_[0]);
  EXPECT_TRUE(Has(All(screens_[1]), "<Carol> hi all")) << All(screens_[1]);
  EXPECT_EQ("> half done", screens_[1][22]) << All(screens_[1]);
  EXPECT_TRUE(Has(All(screens_[2]), "<Alice> half done")) << All(screens_[2]);
}

TEST_F(FullScreenChatTest, TypesOnTwoRows) {
  // The first row has room for 77 after the prompt.
  const auto text = StrCat(std::string(77, 'a'), "bcd");
  Step(text);
  Step("\b\b\b\be");
  Step("\x18"); // CTRL-X
  ChatWithSteps(steps_);
  ASSERT_EQ(3u, screens_.size());
  EXPECT_EQ(StrCat("> ", std::string(77, 'a')), screens_[0][22]) << All(screens_[0]);
  EXPECT_EQ("bcd", screens_[0][23]) << All(screens_[0]);
  EXPECT_EQ(StrCat("> ", std::string(76, 'a'), "e"), screens_[1][22]) << All(screens_[1]);
  EXPECT_EQ("", screens_[1][23]) << All(screens_[1]);
  EXPECT_EQ(">", screens_[2][22]) << All(screens_[2]);
}

TEST_F(FullScreenChatTest, ScrollsBack) {
  for (auto i = 100; i < 150; i++) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local,
                    StrCat("line", i)},
                   200);
  }
  Step("");
  RemoteStep("\x1b[A");
  steps_.push_back([] { Receive("new one"); });
  Snapshot();
  RemoteStep("\x1b[B\x1b[B\x1b[B");
  steps_.push_back([] { Receive("newer"); });
  Snapshot();
  ChatWithSteps(steps_);
  ASSERT_EQ(5u, screens_.size());
  EXPECT_TRUE(Has(screens_[0][2], "line131")) << All(screens_[0]);
  EXPECT_TRUE(Has(screens_[0][20], "line149")) << All(screens_[0]);
  EXPECT_TRUE(Has(screens_[0][21], "PgUp for older")) << All(screens_[0]);
  EXPECT_TRUE(Has(screens_[1][2], "line130")) << All(screens_[1]);
  EXPECT_TRUE(Has(screens_[1][21], "PgDn for newer")) << All(screens_[1]);
  EXPECT_TRUE(Has(screens_[2][2], "line130")) << All(screens_[2]);
  EXPECT_TRUE(Has(screens_[2][21], "1 new, PgDn to see")) << All(screens_[2]);
  EXPECT_TRUE(Has(screens_[3][20], "new one")) << All(screens_[3]);
  EXPECT_TRUE(Has(screens_[3][21], "PgUp for older")) << All(screens_[3]);
  EXPECT_TRUE(Has(screens_[4][20], "newer")) << All(screens_[4]);
}

// Commands that show a lot use the screen, then chat comes back.
TEST_F(FullScreenChatTest, Command) {
  Step("one\r");
  // The space is for the pause after the list.
  Step("/list\r ");
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  EXPECT_TRUE(Has(raw_, "Users in channel")) << raw_;
  EXPECT_FALSE(Has(All(screens_[1]), "Users in channel")) << All(screens_[1]);
  EXPECT_TRUE(Has(All(screens_[1]), "<Alice> one")) << All(screens_[1]);
}

TEST_F(FullScreenChatTest, Join) {
  Step("/join 2\r");
  Step("/join 9\r");
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  EXPECT_TRUE(screens_[0][0].starts_with("Channel 2")) << All(screens_[0]);
  EXPECT_TRUE(Has(All(screens_[0]), "You are in Channel 2")) << All(screens_[0]);
  EXPECT_TRUE(screens_[1][0].starts_with("Channel 2")) << All(screens_[1]);
  EXPECT_TRUE(Has(All(screens_[1]), "A security level of 100 is required")) << All(screens_[1]);
}

TEST_F(FullScreenChatTest, NewCountsMessages) {
  for (auto i = 0; i < 30; i++) {
    send_chat_line(*a()->config(), 1,
                   {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local, "old"},
                   200);
  }
  Step("");
  RemoteStep("\x1b[A");
  // Each takes four rows.
  steps_.push_back([] { Receive(std::string(200, 'a')); });
  steps_.push_back([] { Receive(std::string(200, 'b')); });
  Snapshot();
  RemoteStep("\x1b[B\x1b[B\x1b[B\x1b[B\x1b[B");
  RemoteStep("\x1b[B");
  ChatWithSteps(steps_);
  ASSERT_EQ(5u, screens_.size());
  EXPECT_TRUE(Has(screens_[2][21], "2 new, PgDn to see")) << All(screens_[2]);
  EXPECT_TRUE(Has(screens_[3][21], "1 new, PgDn to see")) << All(screens_[3]);
  EXPECT_TRUE(Has(screens_[4][21], "PgDn for newer")) << All(screens_[4]);
}

TEST_F(FullScreenChatTest, HistoryIsDrawnOnce) {
  for (auto channel = 1; channel <= 2; channel++) {
    for (auto i = 0; i < 200; i++) {
      send_chat_line(*a()->config(), channel,
                     {chat_line_type_t::message, daten_t_now(), "Carol", chat_source_t::local,
                      StrCat("line", i)},
                     200);
    }
  }
  Step("");
  size_t before = 0;
  steps_.push_back([&] { before = raw_.size(); });
  Step("/join 2\r");
  ChatWithSteps(steps_);
  ASSERT_EQ(2u, screens_.size());
  EXPECT_TRUE(Has(screens_[1][20], "line199")) << All(screens_[1]);
  EXPECT_LT(raw_.size() - before, 10000u);
}

// It writes over the screen, so there's a pause before chat is drawn again.
TEST_F(FullScreenChatTest, TimeLeft) {
  wwiv::bbs::bbs_callbacks();
  Step("half");
  // The space is for the pause.
  Step("\x14 ");
  Step("\x18"); // CTRL-X
  ChatWithSteps(steps_);
  ASSERT_EQ(3u, screens_.size());
  EXPECT_TRUE(Has(raw_, "More?")) << raw_;
  EXPECT_TRUE(screens_[1][0].starts_with("Channel 1")) << All(screens_[1]);
  EXPECT_EQ("> half", screens_[1][22]) << All(screens_[1]);
}

// Once while it's shown, and once at the end.
TEST_F(FullScreenChatTest, LongListsPause) {
  helper.user()->set_flag(User::pauseOnPage);
  helper.user()->screen_lines(12);
  helper.sess().num_screen_lines(12);
  Step("/list\r  ");
  ChatWithSteps(steps_);
  const auto first = raw_.find("More?");
  ASSERT_NE(std::string::npos, first) << raw_;
  EXPECT_NE(std::string::npos, raw_.find("More?", first + 1)) << raw_;
}

TEST_F(FullScreenChatTest, SmallScreenUsesLineMode) {
  helper.user()->screen_lines(10);
  Step("");
  ChatWithSteps(steps_);
  EXPECT_FALSE(Has(All(screens_[0]), "/help for help\n")) << All(screens_[0]);
}
