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

#include "bbs/acs.h"
#include "bbs/bbs.h"
#include "bbs/bbsutl.h"
#include "bbs/bbsutl1.h"
#include "bbs/dropfile.h"
#include "bbs/finduser.h"
#include "bbs/utility.h"
#include "common/com.h"
#include "common/input.h"
#include "core/datafile.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/printf.h"
#include "sdk/chains.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <string>
#include <vector>

using namespace wwiv::bbs;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

void delete_chain(size_t chain_num);

static std::string chaindata(int chain_num) {
  const auto& c = a()->chains->at(chain_num);
  return fmt::sprintf("|#2%2d |#1%-32.32s  |#5%-35.35s", chain_num,
                      stripcolors(c.description), c.filename);
}

static void showchains() {
  bout.cls();
  auto abort = false;
  bout.bpla("|#2NN Description                       Path Name", &abort);
  bout.bpla("|#7== --------------------------------  =================================== ", &abort);
  for (auto chain_num = 0; chain_num < size_int(a()->chains->chains()) && !abort; chain_num++) {
    const auto s = chaindata(chain_num);
    bout.bpla(s, &abort);
  }
}

void ShowChainCommandLineHelp() {
  bout.outstr("|#2Macro Value\r\n");
  bout.outstr("|#7===== ===============================================================\r\n");
  bout.outstr("|#1  %% |#9 A single '%' Character\r\n");
  bout.outstr("|#1  %1 |#9 CHAIN.TXT full pathname (legacy parameter)\r\n");
  bout.outstr("|#1  %A |#9 CALLINFO.BBS full pathname \r\n");
  bout.outstr("|#1  %C |#9 CHAIN.TXT full pathname \r\n");
  bout.outstr("|#1  %D |#9 DORIFOx.DEF full pathname \r\n");
  bout.outstr("|#1  %E |#9 DOOR32.SYS full pathname \r\n");
  bout.outstr("|#1  %H |#9 Socket Handle \r\n");
  bout.outstr("|#1  %I |#9 TEMP directory for the instance \r\n");
  bout.outstr("|#1  %K |#9 GFiles Comment File For Archives\r\n");
  bout.outstr("|#1  %M |#9 Modem Baud Rate\r\n");
  bout.outstr("|#1  %N |#9 Node (Instance) number\r\n");
  bout.outstr("|#1  %O |#9 PCBOARD.SYS full pathname\r\n");
  bout.outstr("|#1  %P |#9 ComPort Number\r\n");
  bout.outstr("|#1  %R |#9 DOOR.SYS Full Pathname\r\n");
  bout.outstr("|#1  %S |#9 Com Port Baud Rate\r\n");
  bout.outstr("|#1  %T |#9 Minutes Remaining\r\n");
  bout.outstr("|#1  %V |#9 User Number\r\n");
  bout.outstr("|#1  %U |#9 Users Handle (primary name)\r\n");
  bout.outstr("|#1  %Z |#9Socket port/path '12345' or '/wwiv/bbs/e/1/scratch/wwiv.sock'\r\n");
  bout.nl();
}

static std::string YesNoStringList(bool b, const std::string& yes, const std::string& no) {
  return b ? yes : no;
}

static void list_chain_sponsors(const std::set<short> sponsors, char letter) {
  if (sponsors.empty()) {
    if (letter) {
      bout.print("|#9{:c}) ", letter);
    }
    bout.pl("Registered by: |#2AVAILABLE");
    return;
  }

  const std::string second(letter ? 18 : 15, ' ');
  bool first = true;
  for (const auto& r : sponsors) {
    if (const auto user = a()->users()->readuser(r)) {
      if (first) {
        if (letter) {
          bout.print("|#9{:c}) ", letter);
        }
        bout.outstr("Registered by: |#2");
      } else {
        bout.print("{}|#2", second);
      }
      first = false;
      bout.pl(user->name_and_number());
    }  
  }
}

static void modify_chain_sponsors(int chain_num, chain_t& c) {
  auto done = false;
  do {
    bout.cls();
    bout.litebar(fmt::format("Editing Chain #{}", chain_num));
    list_chain_sponsors(c.regby, 0);
    bout.nl();
    bout.outstr("|#9(A)dd, (R)emove, (Q)uit: Which (A,R,Q) ? ");
    switch (const auto ch = onek("QARQ", true); ch) {
    case 'Q':
      return;
    case 'A': {
      if (c.regby.size() > 5) {
        bout.pl("|#6Only 5 sponsors allowed.");
        bout.pausescr();
        break;
      }
      auto nn = bin.input_upper(30);
      if (const auto user_number = finduser1(nn); user_number > 0) {
        c.regby.insert(static_cast<int16_t>(user_number));
      }
    } break;
    case 'R': {
      auto nn = bin.input_upper(30);
      if (const auto user_number = finduser1(nn); user_number > 0) {
        c.regby.erase(static_cast<int16_t>(user_number));
      }
    } break;
    }
  } while (!done && !a()->sess().hangup());
}

static std::string chain_exec_mode_to_string(const chain_exec_mode_t& t) {
#ifdef __OS2__
  std::vector<std::string> names{"|#2DOOR32 (Socket)", "|#1Emulate DOS Interrupts", 
				   "|#5WWIVFoss OS/2", "|#3STDIO", "|#5NetFoss"};
#else
  std::vector<std::string> names{"|#2DOOR32 (Socket)", 
    		                         "|#1Emulate DOS Interrupts", 
				                         "|#5SyncFoss",        
                                 "|#3STDIO",
                                 "|#5NetFoss",
                                 "|#7Listen Socket Port",
                                 "|#7Listen UNIX Socket",
                                 "|#7WWIVFOSS (Socket Port)"};
#endif
  try {
    return names.at(static_cast<size_t>(t));
  } catch (std::out_of_range&) {
    return names.at(0);
  }
}

static void modify_chain(ssize_t chain_num) {
  auto c = a()->chains->at(chain_num);
  auto done = false;
  do {
    bout.cls();
    bout.litebar(fmt::format("Editing Chain #{}", chain_num));

    bout.print("|#9A) Description  : |#2{}\r\n", c.description);
    bout.print("|#9B) Filename     : |#2{}\r\n", c.filename);
    bout.print("|#9C) ACS          : |#2{}\r\n", c.acs);
    bout.print("|#9D) ANSI         : |#2{}\r\n", (c.ansi ? "|#2Required" : "|#5Optional"));
    bout.print("|#9E) Exec Mode    : |#2{}\r\n", chain_exec_mode_to_string(c.exec_mode));
    if (c.exec_mode == chain_exec_mode_t::netfoss && !netfoss_installed(a()->netfoss_dir())) {
      // NetFoss isn't bundled with WWIV (#1664), so point the sysop at it.
      bout.print("|#6   NetFoss isn't installed in {}\r\n", a()->netfoss_dir().string());
      bout.print("|#6   Download {}\r\n", kNetFossZipUrl);
      bout.print("|#6   and unzip it there. See {}\r\n", kNetFossDocsUrl);
    }
    const auto launch_from = YesNoStringList(c.dir == chain_exec_dir_t::temp, "Temp/Node Directory",
                                             "BBS Root Directory");
    if (c.exec_mode == chain_exec_mode_t::netfoss) {
      bout.pl("|#9F) Launch From  : |08Temp/Node Directory");
    } else {
      bout.print("|#9F) Launch From  : |#2{}\r\n",launch_from);
    }
    bout.print("|#9G) Local only   : |#2{}\r\n", YesNoString(c.local_only));
    bout.print("|#9H) Multi user   : |#2{}\r\n", YesNoString(c.multi_user));
    bout.print("|#9I) Usage        : |#2{}\r\n", c.usage);
    std::string allowed = "QABCDEFGHIKLM[]";
    list_chain_sponsors(c.regby, 'J');
#ifdef _WIN32
  if (c.exec_mode == chain_exec_mode_t::netfoss || c.exec_mode == chain_exec_mode_t::fossil) {
    bout.pl("|#9K) Local CP437  : |08Yes");
  } else {
    bout.print("|#9K) Local CP437  : |#2{}\r\n", YesNoString(c.local_console_cp437));
  }
#endif
    bout.print("|#9L) Pause after  : |#2{}\r\n", YesNoString(c.pause));
    if (Chains::binary_applies(c.exec_mode)) {
      bout.print("|#9M) Binary       : |#2{}\r\n", YesNoString(c.binary));
    } else {
      bout.pl("|#9M) Binary       : |08N/A");
    }
    bout.nl();
    bout.outstr("|#7(|#2Q|#7=|#1Quit|#7) Which (|#1A|#7-|#1M|#7,|#1[|#7=|#1Prev|#7,|#1]|#7=|#1Next|#7) : ");
    allowed.push_back('J');
    const auto ch = onek(allowed, true);
    switch (ch) {
    case 'Q': {
      done = true;
    } break;
    case '[':
      a()->chains->at(chain_num) = c;
      if (--chain_num < 0) {
        chain_num = size_int(a()->chains->chains()) - 1;
      }
      c = a()->chains->at(chain_num);
      break;
    case ']':
      a()->chains->at(chain_num) = c;
      if (++chain_num >= size_int(a()->chains->chains())) {
        chain_num = 0;
      }
      c = a()->chains->at(chain_num);
      break;
    case 'A': {
      bout.nl();
      bout.outstr("|#7New Description? ");
      auto descr = bin.input_text(c.description, 40);
      if (!descr.empty()) {
        c.description = descr;
      }
    } break;
    case 'B': {
      bout.cls();
      ShowChainCommandLineHelp();
      bout.outstr("\r\n|#9Enter Command Line.\r\n|#7:");
      c.filename = bin.input_cmdline(c.filename, 160);
    } break;
    case 'C': {
      bout.nl();
      c.acs = input_acs(bin, bout, "New ACS?", c.acs, 78);
    } break;
    case 'D':
      c.ansi = !c.ansi;
      break;
    case 'E':
      ++c.exec_mode;
#if defined (__OS2__)
      if (c.exec_mode == chain_exec_mode_t::stdio) {
        ++c.exec_mode;
      }
      if (c.exec_mode == chain_exec_mode_t::dos) {
        c.exec_mode++;
      }
      if (c.exec_mode == chain_exec_mode_t::netfoss) {
        c.exec_mode++;
      }
      while (c.exec_mode == chain_exec_mode_t::sock_port ||
             c.exec_mode == chain_exec_mode_t::sock_unix ||
             c.exec_mode == chain_exec_mode_t::sock_wwivfoss) {
        c.exec_mode++;
      }
#elif defined(__unix__)
      if (c.exec_mode == chain_exec_mode_t::dos) {
        c.exec_mode++;
      }
      if (c.exec_mode == chain_exec_mode_t::fossil) {
        c.exec_mode++;
      }
      if (c.exec_mode == chain_exec_mode_t::netfoss) {
        c.exec_mode++;
      }
#endif
      break;
    case 'F':
      if (c.exec_mode == chain_exec_mode_t::netfoss) {
        c.dir = chain_exec_dir_t::temp;
      } else {
        ++c.dir;
      }
      break;
    case 'G':
      c.local_only = !c.local_only;
      break;
    case 'H':
      c.multi_user = !c.multi_user;
      break;
    case 'I': {
      bout.nl();
      bout.outstr("|#5Times Run : ");
      c.usage = bin.input_number(c.usage);
    } break;
    case 'J':
      modify_chain_sponsors(static_cast<int>(chain_num), c);
      break;
    case 'K': {
#ifdef _WIN32
      if (!(c.exec_mode == chain_exec_mode_t::netfoss || c.exec_mode == chain_exec_mode_t::fossil)) {
        c.local_console_cp437 = !c.local_console_cp437;
      }
#endif
    } break;
    case 'L': 
      c.pause = !c.pause;
      break;
    case 'M':
      if (Chains::binary_applies(c.exec_mode)) {
        c.binary = !c.binary;
      }
      break;
    
    }
  } while (!done && !a()->sess().hangup());
  a()->chains->at(chain_num) = c;
}

static void insert_chain(size_t pos) {
  chain_t c{};
  c.description = "** NEW CHAIN **";
  c.filename = "REM";
  c.acs = "user.sl >= 10";
  c.exec_mode = chain_exec_mode_t::none;
  a()->chains->insert(pos, c);
  modify_chain(pos);
}

void delete_chain(size_t chain_num) {
  a()->chains->erase(chain_num);
}

void chainedit() {
  if (!ValidateSysopPassword()) {
    return;
  }
  showchains();
  auto done = false;
  do {
    bout.nl();
    bout.outstr("|#7Chains: (D)elete, (I)nsert, (M)odify, (Q)uit, ? : ");
    const auto ch = onek("QDIM?");
    switch (ch) {
    case '?':
      showchains();
      break;
    case 'Q':
      done = true;
      break;
    case 'M': {
      bout.nl();
      bout.outstr("|#2(Q=Quit) Chain number? ");
      auto r = bin.input_number_hotkey(0, {'Q'}, 0, size_int(a()->chains->chains()), false);
      if (r.key != 'Q' && r.num < size_int(a()->chains->chains())) {
        modify_chain(r.num);
      }
    } break;
    case 'I': {
      if (a()->chains->chains().size() < a()->max_chains) {
        bout.nl();
        bout.outstr("|#2(Q=Quit) Insert before which chain ('$' for end) : ");
        auto r = bin.input_number_hotkey(0, {'$', 'Q'}, 0, size_int(a()->chains->chains()), false);
        if (r.key == 'Q') {
          break;
        }
        const auto chain = (r.key == '$') ? size_int(a()->chains->chains()) : r.num;
        if (chain >= 0 && chain <= size_int(a()->chains->chains())) {
          insert_chain(chain);
        }
      }
    } break;
    case 'D': {
      bout.nl();
      bout.outstr("|#2(Q=Quit) Delete which chain? ");
      auto r = bin.input_number_hotkey(0, {'$', 'Q'}, 0, size_int(a()->chains->chains()), false);
      if (r.key == 'Q') {
        break;
      }
      if (r.num >= 0 && r.num < size_int(a()->chains->chains())) {
        bout.nl();
        bout.print("|#5Delete {}? ", a()->chains->at(r.num).description);
        if (bin.yesno()) {
          delete_chain(r.num);
        }
      }
    } break;
    }
  } while (!done && !a()->sess().hangup());

  a()->chains->Save();
}
