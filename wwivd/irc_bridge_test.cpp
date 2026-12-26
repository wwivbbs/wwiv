/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */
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
/**************************************************************************/
#include "gtest/gtest.h"

#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/filenames.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "sdk/sdk_helper.h"
#include "wwivd/irc_bridge.h"

#include <expected>
#include <functional>
#include <stop_token>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;
using namespace wwiv::wwivd;

typedef std::vector<std::string> Lines;

// Plays the server: hands out one line at a time, and remembers what it's sent.
class FakeConnection final : public IrcConnection {
public:
  std::expected<std::string, std::string> receive() override {
    if (next_ == incoming.size()) {
      return std::unexpected("done");
    }
    if (on_line) {
      on_line(next_);
    }
    return incoming[next_++];
  }
  bool send(const std::string& data) override {
    sent += data;
    return true;
  }

  Lines incoming;
  std::string sent;
  std::function<void(std::size_t)> on_line;

private:
  std::size_t next_{0};
};

class IrcBridgeLoopTest : public testing::Test {
protected:
  void SetUp() override {
    irc.enabled = true;
    irc.chat_channel = 2;
    irc.irc_channel = "#wwiv";
    irc.nick = "TestBBS";
    AddNode(1, INST_LOC_CH2, INST_FLAGS_ONLINE);
    AddNode(2, INST_LOC_CH1, INST_FLAGS_ONLINE);
    AddNode(3, INST_LOC_CH2, INST_FLAGS_NONE);
  }

  void AddNode(int node, int loc, int flags) {
    instancerec ir{};
    ir.number = static_cast<int16_t>(node);
    ir.user = static_cast<int16_t>(node);
    ir.loc = static_cast<uint16_t>(loc);
    ir.flags = static_cast<uint16_t>(flags);
    Instances instances(helper.config());
    ASSERT_TRUE(instances.upsert(node, ir));
  }

  Lines Received(int node) {
    Lines out;
    for (const auto& m : read_all_instance_messages(helper.config(), node)) {
      EXPECT_EQ(instance_message_type_t::chat, m.message_type);
      const auto line = chat_line_from_json(m.message).value();
      out.push_back(StrCat(line.from, ": ", line.text));
    }
    return out;
  }

  SdkHelper helper;
  irc_bridge_config_t irc;
  FakeConnection connection;
  std::stop_source stop;
};

TEST_F(IrcBridgeLoopTest, ToChatLine) {
  auto line = to_chat_line({"rob", "hi", false});
  EXPECT_NE(0u, line.when);
  line.when = 0;
  EXPECT_EQ((chat_line_t{chat_line_type_t::message, 0, "rob", chat_source_t::irc, "hi"}), line);
  line = to_chat_line({"rob", "waves", true});
  line.when = 0;
  EXPECT_EQ((chat_line_t{chat_line_type_t::action, 0, "rob", chat_source_t::irc, "rob waves"}),
            line);
  line = to_chat_line({"a|@N", "|{x}", false});
  EXPECT_EQ("a\xB3@N", line.from);
  EXPECT_EQ("\xB3{x}", line.text);
}

TEST_F(IrcBridgeLoopTest, SendToChatChannel) {
  send_to_chat_channel(helper.config(), irc.chat_channel, to_chat_line({"rob", "hi", false}));
  EXPECT_EQ(Lines{"rob: hi"}, Received(1));
  EXPECT_TRUE(Received(2).empty());
  EXPECT_TRUE(Received(3).empty());
}

// Even if nobody is in chat.
TEST_F(IrcBridgeLoopTest, SendToChatChannel_IsInTheHistory) {
  AddNode(1, INST_LOC_MAIN, INST_FLAGS_ONLINE);
  const auto line = to_chat_line({"rob", "hi", false});
  send_to_chat_channel(helper.config(), irc.chat_channel, line);
  EXPECT_TRUE(Received(1).empty());
  EXPECT_EQ(std::vector<chat_line_t>{line}, read_chat_history(helper.config(), 2, 10));
}

// The BBS doesn't need a restart after a change to chat.ini, so wwivd shouldn't.
TEST_F(IrcBridgeLoopTest, SendToChatChannel_HistoryLinesChange) {
  const auto set_lines = [&](int lines) {
    TextFile f(FilePath(helper.config().root_directory(), CHAT_INI), "wt");
    f.Write(StrCat("[CHAT]\nHISTORY_LINES = ", lines, "\n"));
  };
  const auto one = to_chat_line({"rob", "one", false});
  const auto two = to_chat_line({"rob", "two", false});
  const auto three = to_chat_line({"rob", "three", false});
  set_lines(10);
  send_to_chat_channel(helper.config(), irc.chat_channel, one);
  set_lines(0);
  send_to_chat_channel(helper.config(), irc.chat_channel, two);
  set_lines(10);
  send_to_chat_channel(helper.config(), irc.chat_channel, three);
  EXPECT_EQ((std::vector<chat_line_t>{one, three}), read_chat_history(helper.config(), 2, 10));
}

TEST_F(IrcBridgeLoopTest, SendToChatChannel_Secured) {
  {
    TextFile f(chat_channel_lock_file(helper.config().root_directory(), 2), "wt");
    f.Write("x");
  }
  send_to_chat_channel(helper.config(), irc.chat_channel, to_chat_line({"rob", "hi", false}));
  EXPECT_TRUE(Received(1).empty());
}

TEST_F(IrcBridgeLoopTest, PassesLinesBothWays) {
  connection.incoming = {":srv 001 TestBBS :Welc",
                         "ome\r\n:TestBBS!u@h JOIN #wwiv\r\n",
                         ":srv 353 TestBBS = #wwiv :TestBBS @rob\r\n:rob!u@h PRIVMSG #wwiv :hi\r\n",
                         "x", "x"};
  // Left from before, so it isn't sent.
  ASSERT_TRUE(send_to_irc_bridge(
      helper.config(), 1, 1, {chat_line_type_t::message, 1, "Rob", chat_source_t::local, "old"}));
  irc_bridge_status_t status;
  connection.on_line = [&](std::size_t i) {
    if (i == 3) {
      status = load_irc_bridge_status(helper.config());
      ASSERT_TRUE(
          send_to_irc_bridge(helper.config(), 1, 1,
                             {chat_line_type_t::message, 1, "Rob", chat_source_t::local, "new"}));
    }
  };
  EXPECT_EQ("done", run_irc_connection(stop.get_token(), helper.config(), irc, connection));
  EXPECT_TRUE(status.connected);
  EXPECT_EQ(Lines{"rob: hi"}, Received(1));
  EXPECT_NE(std::string::npos, connection.sent.find("JOIN #wwiv\r\n")) << connection.sent;
  EXPECT_NE(std::string::npos, connection.sent.find("PRIVMSG #wwiv :<Rob> new\r\n"))
      << connection.sent;
  EXPECT_EQ(std::string::npos, connection.sent.find("old")) << connection.sent;
}

TEST_F(IrcBridgeLoopTest, AFloodIsCutShort) {
  std::string flood = ":srv 001 TestBBS :x\r\n:TestBBS!u@h JOIN #wwiv\r\n";
  for (auto i = 0; i < 200; i++) {
    flood += ":rob!u@h PRIVMSG #wwiv :spam\r\n";
  }
  connection.incoming = {flood};
  EXPECT_EQ("done", run_irc_connection(stop.get_token(), helper.config(), irc, connection));
  EXPECT_EQ(30u, Received(1).size());
}

TEST_F(IrcBridgeLoopTest, ALongLineIsCutShort) {
  connection.incoming = {":srv 001 TestBBS :x\r\n:TestBBS!u@h JOIN #wwiv\r\n"
                         ":rob!u@h PRIVMSG #wwiv :" +
                         std::string(60000, 'x') + "\r\n:rob!u@h PRIVMSG #wwiv :hi\r\n"};
  EXPECT_EQ("done", run_irc_connection(stop.get_token(), helper.config(), irc, connection));
  const auto lines = Received(1);
  ASSERT_EQ(2u, lines.size());
  EXPECT_LT(lines[0].size(), 1100u);
  EXPECT_EQ("rob: hi", lines[1]);
}

TEST_F(IrcBridgeLoopTest, NameOfTheBbsIsUtf8) {
  helper.config().system_name("Caf\x82");
  connection.incoming = {"x"};
  EXPECT_EQ("done", run_irc_connection(stop.get_token(), helper.config(), irc, connection));
  EXPECT_NE(std::string::npos, connection.sent.find(" :Caf\xc3\xa9\r\n")) << connection.sent;
}

TEST_F(IrcBridgeLoopTest, Stop_SaysGoodbye) {
  connection.incoming = {""};
  stop.request_stop();
  EXPECT_EQ("", run_irc_connection(stop.get_token(), helper.config(), irc, connection));
  EXPECT_NE(std::string::npos, connection.sent.find("QUIT :")) << connection.sent;
}

TEST_F(IrcBridgeLoopTest, TrustedCerts_FromAFile) {
  const auto path = helper.files().CreateTempFile(
      "ca.pem", "# one\n-----BEGIN CERTIFICATE-----\nAAAA\n-----END CERTIFICATE-----\n"
                "-----BEGIN CERTIFICATE-----\nBBBB\n-----END CERTIFICATE-----\n"
                "-----BEGIN CERTIFICATE-----\ncut off");
  const auto certs = load_trusted_certs(path.string());
  ASSERT_EQ(2u, certs.size());
  EXPECT_NE(std::string::npos, certs[1].find("BBBB"));
}
