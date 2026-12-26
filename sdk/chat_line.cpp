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
#include "sdk/chat_line.h"

#include "core/cereal_utils.h"
#include "core/log.h"
#include "sdk/instance.h"
#include "sdk/instance_message.h"

#include <cereal/archives/json.hpp>
#include <cereal/specialize.hpp>
#include <cereal/types/string.hpp>
#include <exception>
#include <sstream>
#include <string>

using namespace wwiv::core;

CEREAL_SPECIALIZE_FOR_ALL_ARCHIVES(wwiv::sdk::chat_line_type_t,
                                   specialization::non_member_load_save_minimal);
CEREAL_SPECIALIZE_FOR_ALL_ARCHIVES(wwiv::sdk::chat_source_t,
                                   specialization::non_member_load_save_minimal);

namespace cereal {

template <class Archive>
std::string save_minimal(Archive const&, const wwiv::sdk::chat_line_type_t& t) {
  return to_enum_string<wwiv::sdk::chat_line_type_t>(t, {"message", "action", "notice", "whisper"});
}
template <class Archive>
void load_minimal(Archive const&, wwiv::sdk::chat_line_type_t& t, const std::string& s) {
  t = from_enum_string<wwiv::sdk::chat_line_type_t>(s, {"message", "action", "notice", "whisper"});
}

template <class Archive>
std::string save_minimal(Archive const&, const wwiv::sdk::chat_source_t& t) {
  return to_enum_string<wwiv::sdk::chat_source_t>(t, {"local", "irc", "remote_bbs"});
}
template <class Archive>
void load_minimal(Archive const&, wwiv::sdk::chat_source_t& t, const std::string& s) {
  t = from_enum_string<wwiv::sdk::chat_source_t>(s, {"local", "irc", "remote_bbs"});
}

template <class Archive> void serialize(Archive& ar, wwiv::sdk::chat_line_t& n) {
  SERIALIZE(n, type);
  SERIALIZE(n, when);
  SERIALIZE(n, from);
  SERIALIZE(n, source);
  SERIALIZE(n, text);
}

} // namespace cereal

namespace wwiv::sdk {

std::string chat_line_to_json(const chat_line_t& line) {
  std::ostringstream ss;
  {
    auto l = line;
    cereal::JSONOutputArchive ar(ss, cereal::JSONOutputArchive::Options::NoIndent());
    serialize(ar, l);
  }
  // Put it all on one line. The ones in the text are escaped already.
  auto json = ss.str();
  std::erase(json, '\n');
  return json;
}

std::optional<chat_line_t> chat_line_from_json(const std::string& json) {
  try {
    std::istringstream ss(json);
    cereal::JSONInputArchive ar(ss);
    chat_line_t line;
    serialize(ar, line);
    return line;
  } catch (const std::exception& e) {
    LOG(ERROR) << "Unable to read a line of chat: " << e.what();
    return std::nullopt;
  }
}

bool send_chat_line_to_node(const Config& config, int node, const chat_line_t& line, int from_user,
                            int from_node) {
  return send_instance_string(config, instance_message_type_t::chat, node, from_user, from_node,
                              chat_line_to_json(line));
}

void send_chat_line(const Config& config, int channel, const chat_line_t& line, int from_user,
                    int from_node) {
  // Read each time, since the nodes change it.
  Instances instances(config);
  for (const auto& ir : instances) {
    if (ir.node_number() > 0 && ir.node_number() != from_node && ir.online() &&
        ir.loc_code() == INST_LOC_CH1 + channel - 1) {
      send_chat_line_to_node(config, ir.node_number(), line, from_user, from_node);
    }
  }
}

} // namespace wwiv::sdk
