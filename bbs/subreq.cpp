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
/*                                                                        */
/**************************************************************************/
#include "bbs/subreq.h"

#include "bbs/bbs.h"
#include "bbs/connect1.h"
#include "bbs/email.h"
#include "bbs/mmkey.h"
#include "bbs/utility.h"
#include "common/com.h"
#include "common/input.h"
#include "common/output.h"
#include "core/datetime.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/filenames.h"
#include "sdk/subxtr.h"
#include "sdk/net/networks.h"
#include "sdk/net/packets.h"
#include "sdk/net/sub_subscribe.h"
#include "sdk/net/subscribers.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;
using namespace wwiv::strings;

static void maybe_netmail(subboard_network_data_t* ni, bool bAdd) {
  bout.outstr("|#5Send email request to the host now? ");
  if (bin.yesno()) {
    auto title = StrCat("Sub type ", ni->stype);
    if (bAdd) {
      title += " - ADD request";
    } else {
      title += " - DROP request";
    }
    set_net_num(ni->net_num);
    email(title, 1, ni->host, false, 0);
  }
}

static bool display_sub_categories(const Network& net) {
  if (!net.sysnum) {
    return false;
  }

  TextFile ff(FilePath(net.dir, CATEG_NET), "rt");
  if (!ff.IsOpen()) {
    return false;
  }
  bout.nl();
  bout.outstr("Available sub categories are:\r\n");
  auto abort = false;
  std::string s;
  while (!abort && ff.ReadLine(&s)) {
    StringTrim(&s);
    bout.bpla(s, &abort);
  }
  ff.Close();
  return true;
}

static void sub_req(uint16_t main_type, int tosys, const std::string& stype,
                    const Network& net) {
  auto packet = make_sub_request_packet(main_type, tosys, stype, net);
  send_net(&packet.nh, {}, packet.text(), "");

  bout.nl();
  if (main_type == main_type_sub_add_req) {
    bout.print("Automated add request sent to @{}\r\n",tosys);
  } else {
    bout.print("Automated drop request sent to @{}\r\n", tosys);
  }
  bout.pausescr();
}

// Finds the entry for the sub type in the subs.lst files of net. If host is 0,
// asks if each one found is the right one, otherwise it has to be for host.
static std::optional<subs_lst_entry_t> find_hostfor(const Network& net, const std::string& type,
                                                    int16_t host) {
  const auto list = load_subs_lst(net.dir);
  for (const auto& entry : list.entries) {
    if (!iequals(entry.stype, type)) {
      continue;
    }
    if (host) {
      if (host == entry.host) {
        return entry;
      }
      continue;
    }
    bout.nl();
    bout.print("Type: {}\r\n", type);
    bout.print("Host: {}\r\n", entry.host);
    bout.print("Sub : {}\r\n", entry.description);
    bout.nl();
    bout.outstr("|#5Is this the sub you want? ");
    if (bin.yesno()) {
      return entry;
    }
  }
  return std::nullopt;
}

void sub_xtr_del(int n, int nn, int f) {
  // make a copy of the old network info.
  auto xn = a()->subs().sub(n).nets[nn];

  if (f) {
    erase_at(a()->subs().sub(n).nets, nn);
  }
  set_net_num(xn.net_num);
  const auto& net = a()->nets().at(xn.net_num);

  if (xn.host != 0 && valid_system(xn.host)) {
    if (const auto entry = find_hostfor(net, xn.stype, xn.host)) {
      if (entry->options & OPTION_AUTO) {
        bout.outstr("|#5Attempt automated drop request? ");
        if (bin.yesno()) {
          sub_req(main_type_sub_drop_req, xn.host, xn.stype, net);
        }
      } else {
        maybe_netmail(&xn, false);
      }
    } else {
      bout.outstr("|#5Attempt automated drop request? ");
      if (bin.yesno()) {
        sub_req(main_type_sub_drop_req, xn.host, xn.stype, net);
      } else {
        maybe_netmail(&xn, false);
      }
    }
  }
}

bool sub_xtr_add(int n, int nn) {
  // nn may be -1
  while (nn >= size_int(a()->subs().sub(n).nets)) {
    a()->subs().sub(n).nets.push_back({});
  }
  subboard_network_data_t xnp = {};
  // Start with the first network number, only ask if
  // we have more than 1 network to choose from.
  int network_number = 0;
  const auto num_nets = wwiv::stl::ssize(a()->nets());
  if (num_nets == 0) {
    LOG(ERROR) << "Called sub_xtr_add when no networks defined.";
    return false;
  }

  if (num_nets > 1) {
    std::set<char> odc;
    char onx[20];
    onx[0] = 'Q';
    onx[1] = 0;
    auto onxi = 1;
    bout.nl();
    for (auto ii = 0; ii < wwiv::stl::ssize(a()->nets()); ii++) {
      if (ii < 9) {
        onx[onxi++] = static_cast<char>(ii + '1');
        onx[onxi] = 0;
      } else {
        auto odci = (ii + 1) / 10;
        odc.insert(static_cast<char>(odci + '0'));
      }
      bout.print("({}) {}\r\n", ii + 1, a()->nets()[ii].name);
    }
    bout.outstr("Q. Quit\r\n\n");
    bout.outstr("|#2Which network (number): ");
    if (wwiv::stl::ssize(a()->nets()) < 9) {
      auto ch = onek(onx);
      if (ch == 'Q') {
        return false;
      }
      network_number = ch - '1';
    } else {
      auto mmk = mmkey(odc);
      if (mmk == "Q") {
        return false;
      }
      network_number = to_number<int>(mmk) - 1;
    }
    if (network_number >= 0 && network_number < wwiv::stl::ssize(a()->nets())) {
      set_net_num(network_number);
    } else {
      return false;
    }
  }
  xnp.net_num = static_cast<int16_t>(network_number);
  const auto& net = a()->nets()[network_number];

  bout.nl();
  auto stype_len = 7;
  if (net.type == network_type_t::ftn) {
    bout.outstr("|#2What echomail area: ");
    stype_len = 40;
  } else {
    bout.outstr("|#2What sub type? ");
  }
  xnp.stype = bin.input(stype_len, true);
  if (xnp.stype.empty()) {
    return false;
  }

  bool is_hosting = false;
  if (net.type == network_type_t::wwivnet || net.type == network_type_t::internet ||
      net.type == network_type_t::news) {
    bout.outstr("|#5Will you be hosting the sub? ");
    is_hosting = bin.yesno();
  }

  if (is_hosting) {
    const auto file_name = FilePath(net.dir, StrCat("n", xnp.stype, ".net"));
    File file(file_name);
    if (file.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite)) {
      file.Close();
    }

    bout.outstr("|#5Allow auto add/drop requests? ");
    if (bin.noyes()) {
      xnp.flags |= XTRA_NET_AUTO_ADDDROP;
    }

    bout.outstr("|#5Make this sub public (in subs.lst)?");
    if (bin.noyes()) {
      xnp.flags |= XTRA_NET_AUTO_INFO;
      if (display_sub_categories(net)) {
        auto gc = 0;
        while (!gc) {
          bout.nl();
          bout.outstr("|#2Which category is this sub in (0 for unknown/misc)? ");
          auto s = bin.input(3);
          auto i = to_number<uint16_t>(s);
          if (i || s == "0") {
            TextFile ff(FilePath(net.dir, CATEG_NET), "rt");
            while (ff.ReadLine(&s)) {
              int i1 = to_number<uint16_t>(s);
              if (i1 == i) {
                gc = 1;
                xnp.category = i;
                break;
              }
            }
            file.Close();
            if (s == "0") {
              gc = 1;
            } else if (!xnp.category) {
              bout.outstr("Illegal/invalid category.\r\n\n");
            }
          } else {
            if (s.size() == 1 && s.front() == '?') {
              display_sub_categories(net);
              continue;
            }
          } 
        }
      }
    }
  } else if (net.type == network_type_t::ftn) {
    // Set the fake fido node up as the host.
    xnp.host = FTN_FAKE_OUTBOUND_NODE;
    const auto sub_file_name = FilePath(net.dir, StrCat("n", xnp.stype, ".net"));

    auto addresses = ReadFidoSubcriberFile(sub_file_name);
    bool done = false;
    do {
      a()->CheckForHangup();
      bout.nl();
      bout.outstr("|#2Which FTN system (address) is the host? ");
      const auto host = bin.input_text(20);
      try {
        fido::FidoAddress a(host);
        addresses.insert(a);
        if (!WriteFidoSubcriberFile(sub_file_name, addresses)) {
          bout.outstr("ERROR: Unable to add host to subscriber file");
        }
        done = true;
      } catch (const fido::bad_fidonet_address& e) {
        bout.print("Bad Address: {}", e.what());
      }
    } while (!done && !a()->sess().hangup());

  } else {
    const auto entry = find_hostfor(net, xnp.stype, xnp.host);

    if (entry) {
      xnp.host = entry->host;
    } else {
      bout.nl();
      bout.outstr("|#2Which system (number) is the host? ");
      xnp.host = to_number<uint16_t>(bin.input(6));
    }
    if (entry && a()->subs().sub(n).desc.empty()) {
      a()->subs().sub(n).desc = entry->description;
    }

    if (xnp.host == net.sysnum) {
      xnp.host = 0;
    }

    if (xnp.host) {
      if (valid_system(xnp.host)) {
        if (entry) {
          if (entry->options & OPTION_NO_TAG) {
            a()->subs().sub(n).anony |= anony_no_tag;
          }
          bout.nl();
          if (entry->options & OPTION_AUTO) {
            bout.outstr("|#5Attempt automated add request? ");
            if (bin.yesno()) {
              sub_req(main_type_sub_add_req, xnp.host, xnp.stype, net);
            }
          } else {
            maybe_netmail(&xnp, true);
          }
        } else {
          bout.nl();
          bout.outstr("|#5Attempt automated add request? ");
          auto bTryAutoAddReq = bin.yesno();
          if (bTryAutoAddReq) {
            sub_req(main_type_sub_add_req, xnp.host, xnp.stype, net);
          } else {
            maybe_netmail(&xnp, true);
          }
        }
      } else {
        bout.nl();
        bout.outstr("The host is not listed in the network.\r\n");
        bout.pausescr();
      }
    }
  }
  if (nn == -1 || nn >= size_int(a()->subs().sub(n).nets)) {
    // nn will be -1 when adding a new sub.
    a()->subs().sub(n).nets.push_back(xnp);
  } else {
    a()->subs().sub(n).nets[nn] = xnp;
  }
  return true;
}
