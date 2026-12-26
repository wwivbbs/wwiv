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
#include "bbs/chat.h"
#include "bbs/chat_fixture.h"
#include "bbs/instmsg.h"
#include "common/output.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "fmt/format.h"
#include "sdk/chat_line.h"
#include "sdk/instance_message.h"
#include "sdk/irc_bridge.h"
#include "sdk/user.h"

#include "gtest/gtest.h"
#include <chrono>
#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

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

// Others see what was typed, so only colors work in it.
TEST_F(ChatRoomTest, Talk_CodesAreJustText) {
  const auto out = Chat({"a|[2Jb", "c|[1;1Hd", "e|@Nf", "end|@"});
  EXPECT_TRUE(Has(out, "<Alice> a|[2Jb\r\n")) << out;
  EXPECT_TRUE(Has(out, "<Alice> c|[1;1Hd\r\n")) << out;
  EXPECT_TRUE(Has(out, "<Alice> e|@Nf\r\n")) << out;
  EXPECT_TRUE(Has(out, "<Alice> end|@\r\n")) << out;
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

// Only what starts with a / is a command. This used to leave.
TEST_F(ChatRoomTest, X_IsJustText) {
  Chat({"x", "hello"});
  EXPECT_EQ((Lines{"<Alice> x", "<Alice> hello"}), Sent(1));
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

TEST_F(ChatRoomTest, Join_ByShortName) {
  actions_ += "CH2H = lounge\r\nCH3H = #music\r\n";
  AddNode(5, 14, INST_LOC_CH3);
  const auto out = Chat({"/join LOUNGE", "one", "/join #mus", "two", "/list"});
  EXPECT_TRUE(Has(out, "You are in #lounge, Channel 2 with")) << out;
  EXPECT_TRUE(Has(out, "3 - #music, Channel 3")) << out;
  EXPECT_EQ(Lines{"<Alice> one"}, Sent(3));
  EXPECT_EQ(Lines{"<Alice> two"}, Sent(5));
}

TEST_F(ChatRoomTest, Join_ShortNameBeforeName) {
  actions_ += "CH2H = other\r\nCH3H = Channel\r\nCH11A = other\r\n";
  EXPECT_TRUE(Has(Chat({"/join other"}), "You are in #other, Channel 2"));
  EXPECT_TRUE(Has(Chat({"/join channel"}), "You are in #Channel, Channel 3"));
}

// A # in the full name, with no short name.
TEST_F(ChatRoomTest, Join_ByNameWithHash) {
  actions_ += "CH11A = #music\r\n";
  for (const auto* name : {"#music", "music", "#mus", "mus"}) {
    const auto out = Chat({StrCat("/join ", name)});
    EXPECT_TRUE(Has(out, "You are in #music")) << name << ": " << out;
  }
}

TEST_F(ChatRoomTest, InvalidShortNames) {
  actions_ += "CH2H = two words\r\nCH3H = 4\r\nCH4H = a|b\r\n";
  const auto out = Chat({"/list"});
  EXPECT_TRUE(Has(out, "2 - Channel 2")) << out;
  EXPECT_TRUE(Has(out, "3 - Channel 3")) << out;
  EXPECT_TRUE(Has(out, "4 - Channel 4")) << out;
}

TEST_F(ChatRoomTest, MoreThanTenChannels) {
  // Only the name is needed. 11 and 99 don't exist.
  actions_ += "CH12A = Twelve\r\nCH100H = last\r\nCH101A = Too many\r\n";
  AddNode(5, 14, INST_LOC_CH1 + 11);
  AddNode(6, 14, INST_LOC_CH1 + 99);
  const auto out =
      Chat({"/list", "/join 12", "a", "/lock", "/join last", "b", "/join 11", "/join 101"});
  EXPECT_TRUE(Has(out, "12 - Twelve")) << out;
  EXPECT_TRUE(Has(out, "100 - #last")) << out;
  EXPECT_FALSE(Has(out, "11 - ")) << out;
  EXPECT_TRUE(Has(out, "There is no channel 11.")) << out;
  EXPECT_TRUE(Has(out, "There is no channel 101.")) << out;
  EXPECT_TRUE(File::Exists(LockFile(12)));
  EXPECT_EQ((Lines{"<Alice> a", "* Alice secured the channel"}), Sent(5));
  EXPECT_EQ(Lines{"<Alice> b"}, Sent(6));
}

TEST_F(ChatRoomTest, Join_AsksForAChannel) {
  Chat({"/join", "2", "hi"});
  EXPECT_EQ(Lines{"<Alice> hi"}, Sent(3));
}

TEST_F(ChatRoomTest, Join_AsksAgain) {
  // None of the first ones is a channel.
  Chat({"/join", "", "nope", "0", "channel 2", "hi"});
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

// Only the list does, so what's typed after it isn't taken by a pause.
TEST_F(ChatRoomTest, List_Pauses) {
  helper.user()->set_flag(User::flag_ansi | User::pauseOnPage);
  helper.sess().num_screen_lines(10);
  // Y goes on to the next screen, C to the end, and Q stops.
  const auto yes = Chat({"/list", "Y/me waves"});
  EXPECT_TRUE(Has(yes, "More?")) << yes;
  EXPECT_TRUE(Has(yes, "10 - ")) << yes;
  EXPECT_EQ(Lines{"* Alice waves"}, Sent(1));

  const auto all = Chat({"/list", "Cone", "two", "three", "four", "five", "six"});
  EXPECT_EQ(all.find("More?"), all.rfind("More?")) << all;
  EXPECT_TRUE(Has(all, "10 - ")) << all;
  EXPECT_EQ((Lines{"<Alice> one", "<Alice> two", "<Alice> three", "<Alice> four", "<Alice> five",
                   "<Alice> six"}),
            Sent(1));
  EXPECT_TRUE(helper.user()->pause());

  // Q only stops it if nothing was typed after it.
  const auto quit = ChatWithSteps({[this] { Type("/list\rQ"); }});
  EXPECT_TRUE(Has(quit, "More?")) << quit;
  EXPECT_FALSE(Has(quit, "10 - ")) << quit;
  EXPECT_TRUE(helper.user()->pause());
}

TEST_F(ChatRoomTest, List_NoPauseIfTurnedOff) {
  helper.user()->clear_flag(User::pauseOnPage);
  helper.sess().num_screen_lines(10);
  const auto out = Chat({"/list", "hi"});
  EXPECT_FALSE(Has(out, "More?")) << out;
  EXPECT_EQ(Lines{"<Alice> hi"}, Sent(1));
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
