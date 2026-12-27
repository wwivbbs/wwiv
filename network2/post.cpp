/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2016-2022, WWIV Software Services             */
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
#include "network2/post.h"

#include "core/log.h"
#include "core/os.h"
#include "core/scope_exit.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "network2/context.h"
#include "net_core/net_cmdline.h"
#include "sdk/filenames.h"
#include "sdk/subxtr.h"
#include "sdk/msgapi/msgapi.h"
#include "sdk/net/packets.h"
#include "sdk/fido/backbone.h"
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::net;
using namespace wwiv::os;
using namespace wwiv::sdk;
using namespace wwiv::sdk::fido;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;
using namespace wwiv::strings;

namespace wwiv::net::network2 {

static bool find_sub(const Subs& subs, int network_number, const std::string& netname, subboard_t& sub) {
  auto current = 0;
  for (const auto& x : subs.subs()) {
    for (const auto& n : x.nets) {
      if (n.net_num == network_number) {
        if (iequals(netname, n.stype)) {
          // Since the subtype matches, we need to find the subboard base filename.
          // and return that.
          sub = subs.sub(current);
          return true;
        }
      }
    }
    ++current;
  }
  return false;
}

// As net38's network2 does: on a WWIVnet sub that needs network validation, a
// post we would send on to other systems (we host the sub, or gate it to
// another network) waits for the sysop to validate it.  The BBS sends it out
// then (send_net_post), skipping the system it came from.
static bool needs_network_validation(const Context& context, const subboard_t& sub) {
  if (!(sub.anony & anony_val_net) || context.net.type != network_type_t::wwivnet) {
    return false;
  }
  if (sub.nets.size() > 1) {
    return true;
  }
  for (const auto& n : sub.nets) {
    if (n.net_num == context.network_number && n.host == 0) {
      return true;
    }
  }
  return false;
}

// Creates a single element vector of the echotag's info from the backbone list
static std::vector<backbone_t> single_echo_backbone_list(std::vector<backbone_t> backbone,
                                                         std::string echotag) {
  for (const auto& b : backbone) {
    if (b.tag == echotag) {
      return std::vector<backbone_t>{b};
    }
  }
  backbone_t b{echotag, echotag};
  LOG(WARNING) << "Could not find echotag: '" << echotag << "' in backbone file.";
  return std::vector<backbone_t>{b};
}

static bool attempt_auto_add(Context& context, const ParsedNetPacketText& ppt) {
  // Only auto-add to FTN for now
  IniFile ini(context.net.dir / context.net.settings.auto_add_ini, "backbone");
  if (!ini.IsOpen()) {
    LOG(ERROR) << "Unable to auto add subtype, INI file missing: "
               << context.net.settings.auto_add_ini;
    return false;
  }

  const auto backbone_filename = FilePath(context.net.dir, context.net.fido.backbone_filename);
  const auto backbone_echos = ParseBackboneFile(backbone_filename);
  const auto echo = single_echo_backbone_list(backbone_echos, ppt.subtype());
  const auto r = ImportSubsFromBackbone(context.subs, context.net,
                                        static_cast<int16_t>(context.network_number), ini, echo);
  if (r.subs_dirty && r.success) {
    return context.subs.Save();
  } 
  if (!r.success) {
    LOG(ERROR) << "    ! ERROR: Failed to auto add sub to subs.json; subtype: " << ppt.subtype();
  }
  return r.success;
}

// Alpha subtypes are seven characters -- the first must be a letter, but the rest can be any
// character allowed in a DOS filename.This main_type covers both subscriber - to - host and
// host - to - subscriber messages. Minor type is always zero(since it's ignored), and the
// subtype appears as the first part of the message text, followed by a NUL.Thus, the message
// header info at the beginning of the message text is in the format
// SUBTYPE<nul>TITLE<nul>SENDER_NAME<cr / lf>DATE_STRING<cr / lf>MESSAGE_TEXT.
inbound_post_t handle_inbound_post(Context& context, NetPacket& p) {

  const auto verbose = VLOG_IS_ON(1);
  auto at_exit = finally([verbose] {
    if (verbose) {
      LOG(INFO) << "==============================================================";
    }
  });

  auto ppt = ParsedNetPacketText::FromNetPacket(p);
  if (verbose) {
    VLOG(1) << "==============================================================";
    VLOG(1) << "  Processing New Post on subtype: " << ppt.subtype();
    VLOG(1) << "  Title:   " << ppt.title();
    VLOG(1) << "  Sender:  " << ppt.sender();
    VLOG(1) << "  Date:    " << ppt.date();
  }

  subboard_t sub;
  const auto can_auto_add =
      context.net.settings.auto_add && context.net.type == network_type_t::ftn;
  auto found = find_sub(context.subs, context.network_number, ppt.subtype(), sub);
  if (!found && can_auto_add) {
    LOG(INFO) << "      Attempting to auto add area: " << ppt.subtype();
    found = attempt_auto_add(context, ppt);
    if (found) {
      // attempt_auto_add added the sub to context.subs, but `sub` is still
      // the empty default, so look it up again to get the new sub's filename.
      found = find_sub(context.subs, context.network_number, ppt.subtype(), sub);
    }
    if (found) {
      // Log that we added this both in log file and netdat.
      const auto msg = fmt::format("Auto added sub for type: '{}'", ppt.subtype());
      LOG(INFO) << "      " << msg;
      context.netdat().add_message(NetDat::netdat_msgtype_t::normal, msg);
    }
  }

  if (!found) {
    LOG(INFO) << "    ! ERROR: Unable to find message of subtype: " << ppt.subtype();
    LOG(INFO) << "      title: " << ppt.title() << "; writing to dead.net.";
    const auto msg = fmt::format("Unable to find message of subtype: '{}'; writing to dead.net", ppt.subtype());
    context.netdat().add_message(NetDat::netdat_msgtype_t::error, msg);
    return write_deadnet_packet(context.net.dir, p) ? inbound_post_t::not_posted
                                                    : inbound_post_t::error;
  }

  if (!context.api(sub.storage_type).Exist(sub)) {
    // Since the area does not exist, let's create it automatically like WWIV always does.
    const auto created = context.api(sub.storage_type).Create(sub, -1);
    if (!created) {
      const auto msg = fmt::format("Failed to create message area: '{}'; writing to dead.net", sub.filename);
      context.netdat().add_message(NetDat::netdat_msgtype_t::error, msg);
      LOG(INFO) << "    ! ERROR: Failed to create subboard files for sub: '" << sub.filename
                << "'; writing to dead.net.";
      return write_deadnet_packet(context.net.dir, p) ? inbound_post_t::not_posted
                                                      : inbound_post_t::error;
    }
  }

  std::unique_ptr<MessageArea> area(context.api(sub.storage_type).Open(sub, -1));
  if (!area) {
    const auto msg = fmt::format("Failed to open message area: '{}'; writing to dead.net", sub.filename);
    context.netdat().add_message(NetDat::netdat_msgtype_t::error, msg);
    LOG(INFO) << "    ! ERROR Unable to open message area: '" << sub.filename
              << "'; writing to dead.net.";
    return write_deadnet_packet(context.net.dir, p) ? inbound_post_t::not_posted
                                                    : inbound_post_t::error;
  }

  if (area->Exists(p.nh.daten, ppt.title(), p.nh.fromsys, p.nh.fromuser)) {
    const daten_t daten = p.nh.daten;
    const auto msg = fmt::format("Discarding Duplicate Message on sub: {}; daten: {}; title: {}", ppt.subtype(), daten, ppt.title());
    context.netdat().add_message(NetDat::netdat_msgtype_t::normal, msg);
    LOG(INFO) << msg;
    // Handled by discarding it, and it isn't sent on: whoever sent it to us
    // the first time already did that.
    return inbound_post_t::not_posted;
  }

  // TODO(rushfan): Should we let CreateMessage accept the packet directly
  // then we could also check the main_type to ensure it's fine.
  Message msg(&context.api(sub.storage_type));
  msg.header().set_from_system(p.nh.fromsys);
  msg.header().set_from_usernum(p.nh.fromuser);
  msg.header().set_title(ppt.title());
  msg.header().set_from(ppt.sender());
  msg.header().set_daten(p.nh.daten);

  // Set the network number this came in on.  The BBS reads net_number only
  // when the post is flagged as a network post, which (as net38 does) is only
  // when there's more than one network to tell apart.
  msg.header().set_net_number(context.network_number);
  if (context.networks().size() > 1) {
    msg.header().set_net_network_post(true);
  }
  const auto held = needs_network_validation(context, sub);
  if (held) {
    // It isn't sent on; the sysop validates it and the BBS sends it.
    msg.header().set_pending_network(true);
  }
  msg.set_text(ppt.text());

  MessageAreaOptions options{};
  options.send_post_to_network = false;
  // these should already exist if they are needed.
  options.add_re_and_by_line = false;
  if (!area->AddMessage(msg, options)) {
    const auto errmsg = fmt::format("Failed to add message: '{}'; writing to dead.net", ppt.title());
    context.netdat().add_message(NetDat::netdat_msgtype_t::error, errmsg);
    LOG(ERROR) << "    ! ERROR " << errmsg;
    return write_deadnet_packet(context.net.dir, p) ? inbound_post_t::not_posted
                                                    : inbound_post_t::error;
  }
  LOG(INFO) << "    + Posted  '" << ppt.title() << "' on sub: '" << ppt.subtype() << "'.";
    context.netdat().add_message(NetDat::netdat_msgtype_t::post, fmt::format("Posted  '{}' on sub: '{}'",
    ppt.title(), ppt.subtype()));

  if (held) {
    const auto hmsg = fmt::format("Holding post on sub: '{}' for network validation", sub.name);
    context.netdat().add_message(NetDat::netdat_msgtype_t::normal, hmsg);
    LOG(INFO) << "    + " << hmsg;
    return inbound_post_t::held;
  }
  return inbound_post_t::posted;
}

bool handle_new_post(Context& context, NetPacket& p) {
  switch (handle_inbound_post(context, p)) {
  case inbound_post_t::error:
    LOG(ERROR) << "Error on handle_inbound_post";
    return false;
  case inbound_post_t::posted:
    return send_post_to_subscribers(context, p, {p.nh.fromsys});
  case inbound_post_t::held:
  case inbound_post_t::not_posted:
    return true;
  }
  return false;
}

static std::string set_to_string(const std::set<uint16_t>& lines) {
  std::ostringstream ss;
  for (const auto& line : lines) {
    ss << line << std::endl;
  }
  return ss.str();
}

bool send_post_to_subscribers(Context& context, NetPacket& template_packet,
                              const std::set<uint16_t>& subscribers_to_skip) {
  VLOG(1) << "DEBUG: send_post_to_subscribers; skipping: " << set_to_string(subscribers_to_skip);

  if (template_packet.nh.main_type != main_type_new_post) {
    LOG(ERROR) << "Called send_post_to_subscribers on packet of wrong type.";
    LOG(ERROR) << "expected send_post_to_subscribers, got: "
               << main_type_name(template_packet.nh.main_type);
    return false;
  }
  const auto original_subtype = get_subtype_from_packet_text(template_packet.text());
  VLOG(1) << "DEBUG: send_post_to_subscribers; original subtype: " << original_subtype;

  if (original_subtype.empty()) {
    LOG(ERROR) << "No subtype found for packet text.";
    return false;
  }

  subboard_t sub;
  if (!find_sub(context.subs, context.network_number, original_subtype, sub)) {
    const auto msg = fmt::format("Unable to find message of subtype: '{}'; writing to dead.net", original_subtype);
    context.netdat().add_message(NetDat::netdat_msgtype_t::error, msg);
    LOG(INFO) << msg;
    NetPacket p(template_packet.nh, {}, template_packet.text());
    return write_deadnet_packet(context.net.dir, p);
  }
  VLOG(1) << "DEBUG: Found sub: " << sub.name;

  return send_post_to_subscribers(context.networks(), context.network_number, original_subtype, sub,
                                  template_packet, subscribers_to_skip,
                                  subscribers_send_to_t::hosted_and_gated_only);
}

} // namespace wwiv
