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
#ifndef INCLUDED_BBS_CHAT_FIXTURE_H
#define INCLUDED_BBS_CHAT_FIXTURE_H

#include "bbs/bbs_helper.h"
#include "sdk/instance.h"
#include "gtest/gtest.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Drives chat_room() with typed lines, and checks what the caller sees and
// what the other nodes are sent.  This BBS session is node 42.
class ChatRoomTest : public ::testing::Test {
protected:
  void SetUp() override;
  void AddUser(int num, const std::string& name);
  void AddNode(int node, int user, int loc, int flags = wwiv::sdk::INST_FLAGS_ONLINE);

  // Lets this node get messages.
  void Listen();

  // Runs steps in chat, one each time that it waits for a key. They can
  // type more, or do what happens while the caller is typing.
  std::string ChatWithSteps(std::vector<std::function<void()>> steps);
  void Type(const std::string& keys);

  static void GetWhisper(int from_node, int from_user, const std::string& from);

  static void GetMessages();
  void WriteIni();

  // Types each of lines followed by ENTER, then leaves the chatroom.
  // Returns what the caller saw.
  std::string Chat(const std::vector<std::string>& lines);

  // The lines sent to node since the last call, without the ones for entering
  // and leaving.
  std::vector<std::string> Sent(int node);

  static bool Has(const std::string& out, const std::string& text);

  // Links channel to IRC, with the bridge connected.
  void LinkToIrc(int channel);

  // What was left for the bridge since the last call.
  static std::vector<std::string> SentToIrc();

  static std::filesystem::path LockFile(int channel);

  static void Lock(int channel);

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

#endif
