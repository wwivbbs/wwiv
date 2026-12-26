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
#include "bbs/chat_fixture.h"

#include "bbs/chat.h"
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
#include "sdk/chat_line.h"
#include "sdk/filenames.h"
#include "sdk/instance_message.h"
#include "sdk/irc_bridge.h"
#include "sdk/names.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <chrono>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

void ChatRoomTest::SetUp() {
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

void ChatRoomTest::AddUser(int num, const std::string& name) {
  User u;
  u.set_name(name);
  ASSERT_TRUE(a()->users()->writeuser(u, num));
  a()->names()->Add(name, num);
}

void ChatRoomTest::AddNode(int node, int user, int loc, int flags) {
  instancerec ir{};
  ir.number = static_cast<int16_t>(node);
  ir.user = static_cast<int16_t>(user);
  ir.loc = static_cast<uint16_t>(loc);
  ir.flags = static_cast<uint16_t>(flags);
  ASSERT_TRUE(a()->instances().upsert(node, ir));
  std::filesystem::create_directories(a()->config()->scratch_dir(node));
}

void ChatRoomTest::Listen() {
  const auto scratch = a()->config()->scratch_dir(42);
  std::filesystem::create_directories(scratch);
  helper.sess().dirs(Dirs(scratch, scratch, scratch, scratch, scratch));
  helper.sess().SetUserOnline(true);
  helper.sess().SetLogonTime();
  helper.user()->add_extratime(std::chrono::hours(1));
}

std::string ChatRoomTest::ChatWithSteps(std::vector<std::function<void()>> steps) {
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
  steps.push_back([this] { Type("/q\r"); });
  chat_room();
  on_idle = {};
  bout.flush();
  return stripcolors(helper.io()->captured());
}

void ChatRoomTest::Type(const std::string& keys) { helper.io()->push_local_keys(keys); }

void ChatRoomTest::GetWhisper(int from_node, int from_user, const std::string& from) {
  ASSERT_TRUE(send_chat_line_to_node(
      *a()->config(), 42,
      {chat_line_type_t::whisper, daten_t_now(), from, chat_source_t::local, "psst"}, from_user,
      from_node));
  GetMessages();
}

void ChatRoomTest::GetMessages() {
  const auto saved = setiia(std::chrono::milliseconds(1));
  // It does nothing if it's less than that since the last time.
  wwiv::os::sleep_for(std::chrono::milliseconds(5));
  process_inst_msgs();
  setiia(saved);
}

void ChatRoomTest::WriteIni() {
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

std::string ChatRoomTest::Chat(const std::vector<std::string>& lines) {
  WriteIni();
  std::string keys;
  for (const auto& line : lines) {
    keys += StrCat(line, "\r");
  }
  helper.io()->push_local_keys(StrCat(keys, "/q\r"));
  chat_room();
  bout.flush();
  return stripcolors(helper.io()->captured());
}

std::vector<std::string> ChatRoomTest::Sent(int node) {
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

bool ChatRoomTest::Has(const std::string& out, const std::string& text) {
  return out.find(text) != std::string::npos;
}

void ChatRoomTest::LinkToIrc(int channel) {
  irc_ = StrCat("[IRC]\r\nENABLED = Y\r\nCHAT_CHANNEL = ", channel,
                "\r\nCHANNEL = #wwiv\r\n");
  ASSERT_TRUE(save_irc_bridge_status(*a()->config(), {true, daten_t_now(), {"rob", "a|@N"}}));
}

std::vector<std::string> ChatRoomTest::SentToIrc() {
  std::vector<std::string> out;
  for (const auto& line : read_lines_for_irc(*a()->config())) {
    out.push_back(line.prefix + line.text);
  }
  return out;
}

std::filesystem::path ChatRoomTest::LockFile(int channel) {
  return FilePath(a()->bbspath(), StrCat("CHANNEL.", channel));
}

void ChatRoomTest::Lock(int channel) {
  TextFile f(LockFile(channel), "wt");
  f.Write("CAROL");
}
