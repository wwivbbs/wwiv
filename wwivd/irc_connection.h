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
#ifndef INCLUDED_WWIVD_IRC_CONNECTION_H
#define INCLUDED_WWIVD_IRC_CONNECTION_H

#include "sdk/irc_bridge.h"
#include <expected>
#include <memory>
#include <string>
#include <vector>

namespace wwiv::wwivd {

/** A connection to an IRC server. It's closed when this is destroyed. */
class IrcConnection {
public:
  virtual ~IrcConnection() = default;
  /** Returns what has arrived, which may be nothing, without waiting; or why it's closed. */
  [[nodiscard]] virtual std::expected<std::string, std::string> receive() = 0;
  /** Sends all of data. Returns false if the connection is closed. */
  [[nodiscard]] virtual bool send(const std::string& data) = 0;
};

/** The result of connecting, or why it failed. */
using irc_connect_result_t = std::expected<std::unique_ptr<IrcConnection>, std::string>;

/**
 * Connects to the server in config. With TLS, that includes checking its
 * certificate. Gives up after about 10 seconds for each step.
 */
[[nodiscard]] irc_connect_result_t connect_irc(const sdk::irc_bridge_config_t& config);

/** Connects without TLS. */
[[nodiscard]] irc_connect_result_t connect_irc_plain(const sdk::irc_bridge_config_t& config);

#ifdef WWIV_HAS_CRYPTLIB
/** Connects with TLS, using cryptlib. */
[[nodiscard]] irc_connect_result_t connect_irc_tls(const sdk::irc_bridge_config_t& config);
#endif

/**
 * The certificates of the authorities to trust, each as PEM or DER: those in
 * ca_file, or if that's empty, the system's.
 */
[[nodiscard]] std::vector<std::string> load_trusted_certs(const std::string& ca_file);

} // namespace wwiv::wwivd

#endif
