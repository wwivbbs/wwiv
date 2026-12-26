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
#ifndef INCLUDED_SDK_IRC_BRIDGE_H
#define INCLUDED_SDK_IRC_BRIDGE_H

#include "core/datetime.h"
#include "sdk/chat_line.h"
#include "sdk/config.h"

#include <filesystem>
#include <string>
#include <vector>

namespace wwiv::core {
class IniFile;
}

/*
 * What the BBS and the IRC bridge (the program with the connection to the IRC
 * server) share, so that a chat channel can be linked to a channel on IRC.
 *
 * The BBS leaves what callers say in irc_bridge_directory(), and the bridge
 * leaves its status there. The bridge sends what's said on IRC to the nodes in
 * the chat channel as instance messages.
 */
namespace wwiv::sdk {

/** The [IRC] section of chat.ini. */
struct irc_bridge_config_t {
  bool enabled{false};
  /** The chat channel to link, from 1 to 10. */
  int chat_channel{0};
  /** The channel on IRC, like #wwiv. */
  std::string irc_channel;

  // The rest is only for the bridge.

  /** How much of chat_channel's history to keep. This isn't from [IRC]. */
  int history_lines{0};

  std::string server;
  int port{6697};
  /** Use an encrypted connection. */
  bool tls{true};
  /** The nickname that everyone on the BBS shares. */
  std::string nick;
  /** The password for the server, if it needs one. */
  std::string password;
  /**
   * The SHA-256 fingerprint of the server's certificate, as lowercase hex. If
   * it's set, only this certificate is accepted, whoever issued it.
   */
  std::string cert_fingerprint;
  /** A PEM file of the authorities to trust instead of the system's. */
  std::string ca_file;
};

/** Reads the [IRC] section. It's not enabled if it's missing or incomplete. */
irc_bridge_config_t load_irc_bridge_config(const wwiv::core::IniFile& ini);

struct irc_bridge_status_t {
  bool connected{false};
  /** When the bridge last wrote this, which it does at least every 20 seconds. */
  daten_t updated{0};
  /** Who else is in the IRC channel. */
  std::vector<std::string> nicks;
};

std::filesystem::path irc_bridge_directory(const Config& config);

bool save_irc_bridge_status(const Config& config, const irc_bridge_status_t& status);

/**
 * The status the bridge last saved. If there is none, or it's too old for the
 * bridge to still be running, it's not connected. The nicks are safe to display.
 */
irc_bridge_status_t load_irc_bridge_status(const Config& config);

/** A line from the BBS as it's sent to IRC, in UTF-8. */
struct irc_line_t {
  /**
   * Says who it's from, like "<Rob> ". When the text is too long for one
   * message on IRC, each of them starts with this, so that nobody can make one
   * that looks like it's from someone else.
   */
  std::string prefix;
  std::string text;

  bool operator==(const irc_line_t&) const = default;
};

/** What line looks like on IRC, without colors or control codes. */
irc_line_t to_irc_line(const chat_line_t& line);

/** Leaves a line of chat for the bridge. */
bool send_to_irc_bridge(const Config& config, int from_user, int from_instance,
                        const chat_line_t& line);

/** The lines waiting for the bridge, oldest first. Removes them. */
std::vector<irc_line_t> read_lines_for_irc(const Config& config);

/** Converts text from the BBS to what's safe to send: UTF-8 without color or control codes. */
std::string bbs_text_to_irc(const std::string& text);

/**
 * Converts text from IRC, which anyone may have written, to what's safe to
 * display: CP437 without control codes, IRC formatting or WWIV pipe codes.
 */
std::string irc_text_to_bbs(const std::string& text);

} // namespace wwiv::sdk

#endif
