/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2015-2022, WWIV Software Services             */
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
#include "wwivutil/net/req.h"

#include "core/command_line.h"
#include "core/datetime.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "sdk/bbslist.h"
#include "sdk/net/networks.h"
#include "sdk/net/packets.h"
#include "sdk/net/sub_subscribe.h"

#include <iostream>
#include <string>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::strings;

namespace wwiv::wwivutil {

std::string SubReqCommand::GetUsage() const {
  std::ostringstream ss;
  ss << "Usage:   req <A|D> <subtype> <host>" << std::endl;
  ss << "Example: req A GENCHAT 1" << std::endl;
  return ss.str();
}

bool SubReqCommand::AddSubCommands() {
  add_argument({"net", "Network number to use (i.e. 0).", "0"});

  return true;
}

int SubReqCommand::Execute() {
  const Networks networks(*config()->config());
  if (!networks.IsInitialized()) {
    LOG(ERROR) << "Unable to load networks.";
    return 1;
  }

  const auto r = this->remaining();
  if (r.size() < 3) {
    std::cout << GetUsage() << GetHelp();
    return 2;
  }

  const auto net = stl::at(config()->networks(),arg("net").as_int());
  const auto packet_filename = create_pend(net.dir, false, 'r');
  const auto add_drop = upcase(stl::at(r, 0).front());

  const auto host = to_number<uint16_t>(stl::at(r, 2));
  const auto& subtype = stl::at(r, 1);
  const uint16_t main_type = add_drop == 'A' ? main_type_sub_add_req : main_type_sub_drop_req;
  const auto packet = make_sub_request_packet(main_type, host, subtype, net);
  const auto ok = write_wwivnet_packet(FilePath(net.dir, packet_filename), packet);
  if (!ok) {
    LOG(ERROR) << "Error writing packet: " << packet_filename;
    return 1;
  }
  LOG(INFO) << "Wrote Packet: " << packet_filename;
  return 0;
}

}
