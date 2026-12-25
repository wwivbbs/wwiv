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
#include "wwivd/irc_bridge.h"

#include "core/datetime.h"
#include "core/file.h"
#include "core/inifile.h"
#include "core/log.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "sdk/filenames.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"
#include "wwivd/sessions.h"
#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

namespace wwiv::wwivd {

namespace {

using clock = std::chrono::steady_clock;

constexpr auto POLL_INTERVAL = 250ms;
// The BBS takes a status older than 60 seconds to mean that wwivd is gone.
constexpr auto STATUS_INTERVAL = 15s;
constexpr auto STATUS_RETRY = 2s;
constexpr auto FIRST_RETRY = 15s;
constexpr auto LAST_RETRY = 600s;
// A connection that lasted this long was a good one.
constexpr auto GOOD_CONNECTION = 300s;

// Far longer than a line can be, so this isn't an IRC server.
constexpr std::size_t MAX_BUFFER = 64 * 1024;
// The rest of a longer line is left out. IRC's limit is 512 bytes, but some
// servers allow a bit more.
constexpr std::size_t MAX_LINE = 1024;

} // namespace

std::string format_irc_line(const irc_chat_line_t& line) {
  const auto nick = irc_text_to_bbs(line.nick);
  const auto text = irc_text_to_bbs(line.text);
  if (line.action) {
    return fmt::format("|#9* {} {}|#6 [IRC]", nick, text);
  }
  return fmt::format("|#9From {}|#6 [IRC]|#1: {}", nick, text);
}

void send_to_chat_channel(const Config& config, int channel, const std::string& text) {
  if (File::Exists(chat_channel_lock_file(config.root_directory(), channel))) {
    return;
  }
  // Read each time, since the nodes change it.
  Instances instances(config);
  for (const auto& ir : instances) {
    if (ir.node_number() > 0 && ir.online() && ir.loc_code() == INST_LOC_CH1 + channel - 1) {
      send_instance_string(config, instance_message_type_t::irc, ir.node_number(), 0, 0, text);
    }
  }
}

std::string run_irc_connection(const std::stop_token& st, const Config& config,
                               const irc_bridge_config_t& irc, IrcConnection& connection) {
  IrcSession session(irc, bbs_text_to_irc(config.system_name()), clock::now());
  // Someone could flood the channel, and each line is a file for every node.
  RateLimiter from_irc(30, 500ms);
  irc_bridge_status_t status;
  auto next_status = clock::now();
  auto dropping = false;
  std::string buffer;

  while (true) {
    const auto data = connection.receive();
    if (!data) {
      return data.error();
    }
    const auto now = clock::now();
    buffer += *data;
    for (auto end = buffer.find('\n'); end != std::string::npos; end = buffer.find('\n')) {
      session.receive(std::string_view(buffer).substr(0, std::min(end, MAX_LINE)), now);
      buffer.erase(0, end + 1);
    }
    if (buffer.size() > MAX_BUFFER) {
      return "the server sent a line that's too long";
    }

    for (const auto& line : session.take_chat()) {
      if (from_irc.allow(now)) {
        dropping = false;
        send_to_chat_channel(config, irc.chat_channel, format_irc_line(line));
      } else if (!dropping) {
        dropping = true;
        LOG(WARNING) << "IRC: too much is being said in " << irc.irc_channel
                     << "; not showing all of it.";
      }
    }

    session.tick(now);
    if (!session.error().empty()) {
      return session.error();
    }

    if (session.joined() != status.connected) {
      status.connected = session.joined();
      next_status = now;
      // Before the status says that we're here, all that's waiting is old.
      if (status.connected) {
        (void)read_lines_for_irc(config);
      }
    } else if (status.connected) {
      for (const auto& line : read_lines_for_irc(config)) {
        session.say(line);
      }
    }
    if (auto nicks = session.nicks(); nicks != status.nicks) {
      status.nicks = std::move(nicks);
      // Soon, but not for each one when many leave at once.
      next_status = std::min(next_status, now + 1s);
    }
    if (now >= next_status) {
      status.updated = daten_t_now();
      if (save_irc_bridge_status(config, status)) {
        next_status = now + STATUS_INTERVAL;
      } else {
        LOG(ERROR) << "IRC: unable to save the status for the BBS.";
        next_status = now + STATUS_RETRY;
      }
    }

    std::string out;
    for (const auto& line : session.take_output(now)) {
      out += StrCat(line, "\r\n");
    }
    if (!out.empty() && !connection.send(out)) {
      return "unable to send to the server";
    }

    // Only wait once everything that has arrived is read.
    if (data->empty() && !sleep_unless_stopped(st, POLL_INTERVAL)) {
      (void)connection.send("QUIT :The BBS is shutting down\r\n");
      return {};
    }
    if (st.stop_requested()) {
      return {};
    }
  }
}

static void irc_bridge_loop(const std::stop_token& st, const Config& config,
                            const irc_bridge_config_t& irc) {
  std::chrono::seconds retry = FIRST_RETRY;
  while (!st.stop_requested()) {
    LOG(INFO) << "IRC: connecting to " << irc.server << ":" << irc.port
              << (irc.tls ? " with TLS" : " without encryption");
    const auto started = clock::now();
    std::string why;
    if (const auto connection = connect_irc(irc, st); connection) {
      why = run_irc_connection(st, config, irc, **connection);
    } else {
      why = connection.error();
    }
    // Tell the BBS right away.
    if (!save_irc_bridge_status(config, {})) {
      LOG(ERROR) << "IRC: unable to tell the BBS that the link is down.";
    }
    if (st.stop_requested()) {
      break;
    }
    if (clock::now() - started >= GOOD_CONNECTION) {
      retry = FIRST_RETRY;
    }
    LOG(ERROR) << "IRC: " << why << ". Trying again in " << retry.count() << " seconds.";
    if (!sleep_unless_stopped(st, retry)) {
      break;
    }
    retry = std::min<std::chrono::seconds>(retry * 2, LAST_RETRY);
  }
  LOG(INFO) << "IRC: disconnected.";
}

void start_irc_bridge(const Config& config, Sessions& sessions) {
  const IniFile ini(FilePath(config.root_directory(), CHAT_INI), "IRC");
  if (!ini.IsOpen()) {
    return;
  }
  const auto irc = load_irc_bridge_config(ini);
  if (!irc.enabled) {
    return;
  }
  if (irc.server.empty() || irc.nick.empty() || irc.port < 1 || irc.port > 65535) {
    LOG(ERROR) << "The [IRC] section of chat.ini needs a SERVER, a PORT and a NICK.";
    return;
  }
  // config outlives sessions (see Main), and irc is copied.
  sessions.start([&config, irc](const std::stop_token& st) { irc_bridge_loop(st, config, irc); });
}

} // namespace wwiv::wwivd
