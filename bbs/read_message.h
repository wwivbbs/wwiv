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
/**************************************************************************/
#ifndef INCLUDED_BBS_READ_MESSAGE_H
#define INCLUDED_BBS_READ_MESSAGE_H

#include <optional>
#include <set>
#include <string>
#include <vector>
#include "sdk/subxtr.h"

struct messagerec;

enum class MessageFlags {
  NOT_VALIDATED,
  NOT_NETWORK_VALIDATED,
  FORCED,
  PERMANENT,
  LOCAL,
  PRIVATE,
  FTN,
  WWIVNET
};

struct Type2MessageData {
  std::string to_user_name;
  std::string from_user_name;
  std::string date;
  // Parsed out message text, no header information.
  std::string message_text;
  // Raw text as it came from readfile
  std::string raw_message_text;
  std::string from_sys_name;
  std::string from_sys_loc;

  std::string title;
  // Who verified the source of this mail, or empty if nobody did.  It has its own field since
  // the sender picks the title.
  std::string source_verified;
  std::set<MessageFlags> flags;
  int message_number{0};
  int total_messages{0};
  std::string message_area;

  // mailrec.anony flag.
  uint8_t message_anony{0};
  bool use_msg_command_handler{true};
  bool email{false};
  wwiv::sdk::subboard_t sub;
};

std::optional<Type2MessageData> read_type2_message(messagerec* msg, uint8_t an, bool readit,
                                                   const std::string& file_name, int from_sys_num,
                                                   int from_user);

// The part of read_type2_message that needs no session: splits the raw text
// of a type-2 message into data's from_user_name, date, message_text (the
// text after the date line), raw_message_text and to_user_name.
void parse_type2_message_text(const std::string& raw, Type2MessageData& data);

// The lines the message reader shows for message_text, before colors are
// interpreted: lines are wrapped at line_length, and control lines (^D) are
// hidden unless controlcodes (^D0 lines) or optional_lines allows them.
std::vector<std::string> split_wwiv_message_lines(const std::string& message_text,
                                                  bool controlcodes, int optional_lines,
                                                  int line_length);


enum class ReadMessageOption {
  NONE,
  // Opens the Jump to Message Dialog
  JUMP_TO_MSG,
  NEXT_MSG,
  PREV_MSG,
  LIST_TITLES,
  COMMAND,
  READ_MESSAGE
};

struct ReadMessageResult {
  ReadMessageOption option = ReadMessageOption::NONE;
  char command = 0;
  std::string data;
  int lines_start = 0;
  int lines_end = 20;
  // only used with GOTO_MSG
  int msgnum{0};
};

// Shows text in the traditional reader, handling the control codes in it.  Sets next when the
// caller asks for the next message.
void display_message_text(const std::string& text, bool* next);

ReadMessageResult display_type2_message(int& msgnum, Type2MessageData& msg, bool* next);

ReadMessageResult read_post(int& msgnum, bool *next, int *val);

#endif
