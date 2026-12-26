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
#ifndef INCLUDED_SDK_CHAT_LINE_H
#define INCLUDED_SDK_CHAT_LINE_H

#include "core/datetime.h"
#include "sdk/config.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace wwiv::core {
class IniFile;
}

/*
 * A line of multi-user chat. It's data, not finished text, so that each
 * caller's node decides what it looks like.
 */
namespace wwiv::sdk {

enum class chat_line_type_t {
  /** <Rob> hello */
  message,
  /** * Rob waves. The name is part of the text. */
  action,
  /** * Rob joined. The name is part of the text. */
  notice,
  /** Only for one person. */
  whisper
};

/** Where a line was typed. */
enum class chat_source_t {
  /** On this BBS. */
  local,
  /** On IRC, by anyone at all. */
  irc,
  /** On another WWIV BBS. Nothing sends this yet. */
  remote_bbs
};

struct chat_line_t {
  chat_line_type_t type{chat_line_type_t::message};
  daten_t when{0};
  /** The name of who it's from. */
  std::string from;
  chat_source_t source{chat_source_t::local};
  std::string text;

  bool operator==(const chat_line_t&) const = default;
};

std::string chat_line_to_json(const chat_line_t& line);
std::optional<chat_line_t> chat_line_from_json(const std::string& json);

/** Sends line to one node. from_user and from_node are 0 if it's not from a caller. */
bool send_chat_line_to_node(const Config& config, int node, const chat_line_t& line,
                            int from_user = 0, int from_node = 0);

/**
 * Sends line to every node in the chat channel, except for from_node. Also adds
 * it to the channel's history, which keeps the last history_lines. Notices, and
 * what's said while the channel is secured, aren't kept.
 */
void send_chat_line(const Config& config, int channel, const chat_line_t& line, int history_lines,
                    int from_user = 0, int from_node = 0);

/** While this file exists, the chat channel is secured, and is private to those in it. */
std::filesystem::path chat_channel_lock_file(const std::filesystem::path& bbsdir, int channel);

/** How many lines to keep for channel. 0 is none. ini is the [CHAT] section of chat.ini. */
int chat_history_lines(const wwiv::core::IniFile& ini, int channel);

std::filesystem::path chat_history_file(const Config& config, int channel);

/** The last lines said in channel, up to max of them, oldest first. */
std::vector<chat_line_t> read_chat_history(const Config& config, int channel, int max);

} // namespace wwiv::sdk

#endif
