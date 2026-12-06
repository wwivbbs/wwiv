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
#include "bbs/sr.h"

#include "bbs/batch.h"
#include "bbs/bbs.h"
#include "bbs/crc.h"
#include "bbs/execexternal.h"
#include "bbs/received_files.h"
#include "bbs/srrcv.h"
#include "bbs/srsend.h"
#include "bbs/stuffin.h"
#include "bbs/sysoplog.h"
#include "bbs/utility.h"
#include "bbs/xfer.h"
#include "common/com.h"
#include "common/datetime.h"
#include "common/input.h"
#include "common/output.h"
#include "core/numbers.h"
#include "core/scope_exit.h"
#include "core/strings.h"
#include "sdk/protocols.h"
#include "fmt/printf.h"
#include "local_io/keycodes.h"
#include "local_io/local_io.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

using namespace std::chrono;
using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::local::io;
using namespace wwiv::strings;
using wwiv::sdk::Protocols;
using wwiv::sdk::active_driver;
using wwiv::sdk::protocol_driver_t;
using wwiv::sdk::protocol_t;

unsigned char checksum = 0;

void calc_CRC(unsigned char b) {
  checksum = checksum + b;

  crc ^= (static_cast<uint16_t>(b) << 8);
  for (auto i = 0; i < 8; i++) {
    if (crc & 0x8000) {
      crc = crc << 1;
      crc ^= 0x1021;
    } else {
      crc = crc << 1;
    }
  }
}


char gettimeout(long ds, bool *abort) {
  if (bin.bkbhitraw()) {
    return bin.bgetchraw();
  }

  const seconds d(ds);
  const auto d1 = steady_clock::now();
  while (steady_clock::now() - d1 < d && !bin.bkbhitraw() && !a()->sess().hangup() && !*abort) {
    if (bout.localIO()->KeyPressed()) {
      if (const auto ch = bout.localIO()->GetChar(); ch == 0) {
        bout.localIO()->GetChar();
      } else if (ch == ESC) {
        *abort = true;
      }
    }
    a()->CheckForHangup();
  }
  return bin.bkbhitraw() ? bin.bgetchraw() : 0;
}


const protocol_t* protocol(int num) { return a()->protocols->by_number(num); }

static bool run_external_protocol(const protocol_t& prot, const std::filesystem::path& path,
                           bool bSending) {
  bout.nl();
  if (bSending) {
    bout.outstr("-=> Beginning file transmission, Ctrl+X to abort.\r\n");
  } else {
    bout.outstr("-=> Ready to receive, Ctrl+X to abort.\r\n");
  }
  // Use this since fdsz doesn't like 115200
  const auto xfer_speed = std::to_string(std::min<int>(a()->modem_speed_, 57600));
  const auto primary_port= fmt::format("{:d}", a()->primary_port());
  wwiv::bbs::CommandLine cl(bSending ? prot.send_command : prot.receive_command);
  cl.args(xfer_speed, primary_port, path.string(), xfer_speed);
  if (!cl.empty()) {
    a()->ClearTopScreenProtection();
    auto at_exit = finally([] { a()->UpdateTopScreen(); });
    bout.localIO()->Puts(fmt::format("{} is currently online at {} bps\r\n\r\n",
                                     a()->user()->name_and_number(), a()->modem_speed_));
    bout.localIO()->Puts(cl.cmdline());
    bout.localIO()->Puts("\r\n");
    if (a()->sess().incom()) {
      const auto exit_code = ExecuteExternalProgram(
          cl, Protocols::exec_flags(prot, a()->spawn_option(SPAWNOPT_PROT_SINGLE)));
      if (bSending) {
        return exit_code == prot.ok_exit_code;
      }
      // The program may have kept the name's case from the caller's side.
      return wwiv::bbs::find_received_file(path);
    }
  }
  return false;
}


static bool has_command(const protocol_t& p, xfertype xt) {
  switch (xt) {
  case xfertype::xf_up:
  case xfertype::xf_up_temp:
    return !p.receive_command.empty();
  case xfertype::xf_down:
  case xfertype::xf_down_temp:
    return !p.send_command.empty();
  case xfertype::xf_up_batch:
    return !p.receive_batch_command.empty();
  case xfertype::xf_down_batch:
    return !p.send_batch_command.empty();
  case xfertype::xf_none:
    break;
  }
  return false;
}

bool ok_prot(int num, xfertype xt) {
  if (xt == xfertype::xf_none) {
    return false;
  }
  if (num == Protocols::kBatch) {
    // Adds the file to the batch queue.
    return xt == xfertype::xf_up || xt == xfertype::xf_down;
  }
  const auto* p = protocol(num);
  if (!p) {
    return false;
  }
  // What each built-in driver can do.
  switch (active_driver(*p)) {
  case protocol_driver_t::none:
    return has_command(*p, xt);
  case protocol_driver_t::ascii:
    return xt == xfertype::xf_down || xt == xfertype::xf_down_temp;
  case protocol_driver_t::xmodem:
    // Stop using the legacy XModem
    return false;
  case protocol_driver_t::xmodem_crc:
    return xt != xfertype::xf_up_batch && xt != xfertype::xf_down_batch;
  case protocol_driver_t::zmodem:
    // INTERNALZMODEM = N in wwiv.ini turns off the built-in Zmodem. An
    // external program in Zmodem's place is still offered.
    if (!a()->IsUseInternalZmodem()) {
      return false;
    }
    [[fallthrough]];
  case protocol_driver_t::ymodem:
    // Batch downloads too, but no batch uploads.
    return xt != xfertype::xf_up_batch;
  }
  return false;
}

static char prot_key(int num) {
  const auto s = prot_name(num);
  return to_upper_case_char(s.front());
}

std::string prot_name(int num) {
  if (num == Protocols::kBatch) {
    return "Batch";
  }
  if (const auto* p = protocol(num)) {
    return p->description;
  }
  return "-=>NONE<=-";
}

struct AvailableProtocol {
  int protocol_number{-1};
  char key{0};
  std::string name;
};

static constexpr char BASE_CHAR = '!';

static char create_default_key(int i) {
  if (i < 10) {
    return static_cast<char>('0' + i);
  }
  return static_cast<char>(BASE_CHAR + i - 10);
}

class AvailableProtocols {
public:
  AvailableProtocols(xfertype t, wwiv::sdk::User& user) : xt(t), u(user) {
    if (ok_prot(u.default_protocol(), xt)) {
      default_protocol = u.default_protocol();
    }

    const auto maxprot = a()->protocols->max_number();
    std::set<char> override_keys;
    for (auto i = 1; i <= maxprot; i++) {
      if (!ok_prot(i, xt)) {
        continue;
      }
      auto key = prot_key(i);
      if (auto [_, inserted] = override_keys.insert(key); !inserted) {
        key = create_default_key(i);
      }
      allowed_keys.push_back(key);
      AvailableProtocol a;
      a.key = key;
      a.name = prot_name(i);
      a.protocol_number = i;
      prots.emplace_back(a);
    }

    if (!default_protocol) {
      default_protocol = only().value_or(0);
    }
    if (default_protocol) {
      allowed_keys.push_back('\r');
    }
  }

  std::optional<int> only() {
    if (prots.size() != 1) {
      return std::nullopt;
    }
    return prots.front().protocol_number;
  }

  // nullopt (get_protocol returns -1) to abort, or a protocol number; 0
  // for "Don't Transfer", which skips this file without aborting.
  std::optional<int> protocol_for_key(char key) {
    if (key == 'Q') {
      return std::nullopt;
    }
    if (key == '0') {
      return 0;
    }
    if (key == '\r') {
      return default_protocol;
    }
    for (const auto& p : prots) {
      if (key == p.key) {
        if (!u.default_protocol()) {
          u.default_protocol(p.protocol_number);
        }
        return {p.protocol_number};
      }
    }
    return std::nullopt;
  }

  int default_protocol{0};
  std::string allowed_keys{"Q?0"};
  std::vector<AvailableProtocol> prots;
  xfertype xt{xfertype::xf_none};
  wwiv::sdk::User& u;
};

bool show_protocols(const std::vector<AvailableProtocol>& prots) {
  bout.outstr("|#1Available Protocols:\r\n\n");
  bout.outstr("|#9[|#2Q|#9] |#9Abort Transfer(s)\r\n");
  bout.outstr("|#9[|#20|#9] |#9Don't Transfer\r\n");

  for (const auto& p : prots) {
    bout.print("|#9[|#2{}|#9] |#9{}\r\n", p.key, p.name);
  }
  bout.nl(2);
  return true;
}

int get_protocol(xfertype xt) {
  AvailableProtocols avail(xt, *a()->user());
  show_protocols(avail.prots);

  while (true) {
    std::string prompt = "Protocol (?=list) : ";

    if (avail.default_protocol) {
      const auto dname = prot_name(avail.default_protocol);
      prompt = fmt::format("Protocol (?=list, <C/R>={}) : ", dname);
    }

    bout.print("|#7{}", prompt);
    if (const auto ch = onek(avail.allowed_keys); ch != '?') {
      return avail.protocol_for_key(ch).value_or(-1);
    }
    show_protocols(avail.prots);
  }
}

void ascii_send(const std::filesystem::path& path, bool* sent, double* percent) {

  if (File file(path); file.Open(File::modeBinary | File::modeReadOnly)) {
    auto file_size = file.length();
    file_size = std::max<File::size_type>(file_size, 1);
    char b[2048];
    auto num_read = file.Read(b, 1024);
    auto total_bytes = 0L;
    auto abort = false;
    while (num_read && !a()->sess().hangup() && !abort) {
      auto buffer_pos = 0;
      while (!a()->sess().hangup() && !abort && buffer_pos < num_read) {
        a()->CheckForHangup();
        bout.outchr(b[buffer_pos++]);
        bin.checka(&abort);
      }
      total_bytes += buffer_pos;
      bin.checka(&abort);
      num_read = file.Read(b, 1024);
    }
    file.Close();
    if (!abort) {
      *sent = true;
    } else {
      *sent = false;
      a()->user()->set_dk(a()->user()->dk() + bytes_to_k(total_bytes));
    }
    *percent = static_cast<double>(total_bytes) / static_cast<double>(file_size);
  } else {
    bout.nl();
    bout.outstr("File not found.\r\n\n");
    *sent = false;
    *percent = 0.0;
  }
}

void transfer_file(int num, const std::filesystem::path& path, bool* xferred, double* percent,
                   bool bSend) {
  const auto* p = protocol(num);
  if (!p) {
    return;
  }
  const auto driver = active_driver(*p);
  if (driver == protocol_driver_t::none) {
    *xferred = run_external_protocol(*p, path, bSend);
    return;
  }
  double unused_percent = 0.0;
  if (!percent) {
    percent = &unused_percent;
  }
  if (driver == protocol_driver_t::ascii) {
    // Just prints the file, so it works at the local console too.
    if (bSend) {
      ascii_send(path, xferred, percent);
    }
    return;
  }
  if (!a()->sess().incom()) {
    bout.print("Would use internal {}\r\n", p->description);
    return;
  }
  switch (driver) {
  case protocol_driver_t::ascii:
    break;
  case protocol_driver_t::xmodem:
    if (bSend) {
      xymodem_send(path, xferred, percent, false, false, false);
    } else {
      xymodem_receive(path.string(), xferred, false);
    }
    break;
  case protocol_driver_t::xmodem_crc:
  case protocol_driver_t::ymodem:
    if (bSend) {
      xymodem_send(path, xferred, percent, true, driver == protocol_driver_t::ymodem, false);
    } else {
      xymodem_receive(path.string(), xferred, true);
    }
    break;
  case protocol_driver_t::zmodem:
    if (bSend) {
      zmodem_send(path, xferred, percent);
    } else {
      *xferred = zmodem_receive(path);
    }
    break;
  case protocol_driver_t::none:
    break;
  }
}

void send_file(const std::filesystem::path& path, bool* sent, bool* abort, const std::string& sfn,
               int dn, long fs) {
  *sent = false;
  *abort = false;
  int nProtocol;
  if (fs < 0) {
    nProtocol = get_protocol(xfertype::xf_none);
  } else {
    nProtocol = get_protocol(dn == -1 ? xfertype::xf_down_temp : xfertype::xf_down);
  }
  auto ok = false;
  auto percent = 0.0;
  auto opt = wwiv::sdk::files::FileName::FromUnaligned(sfn);
  if (!opt) {
    LOG(ERROR) << "Failed to align filename: " << sfn;
    *abort = true;
    bout.nl();
    bout.print("Internal Error: Failed to align filename: {}", sfn);
    return;
  }
  if (a()->batch().contains_file(opt.value())) {
    *sent = false;
    if (nProtocol > 0) {
      bout.nl();
      bout.outstr("That file is already in the batch queue.\r\n\n");
    } else if (nProtocol == -1) {
      *abort = true;
    }
  } else {
    switch (nProtocol) {
    case -1:
      *abort = true;
      ok = true;
      break;
    case 0:
      ok = true;
      break;
    case Protocols::kBatch:
      ok = true;
      if (a()->batch().size() >= a()->max_batch) {
        bout.nl();
        bout.outstr("No room left in batch queue.\r\n\n");
        *sent = false;
        *abort = false;
      } else {
        if (nsl() <=
            a()->batch().dl_time_in_secs() + time_to_transfer(fs, a()->modem_speed_).count()) {
          bout.nl();
          bout.outstr("Not enough time left in queue.\r\n\n");
          *sent = false;
          *abort = false;
        } else {
          if (dn == -1) {
            bout.nl();
            bout.outstr("Can't add temporary file to batch queue.\r\n\n");
            *sent = false;
            *abort = false;
          } else {
            const BatchEntry b(sfn, dn, fs, true);
            a()->batch().AddBatch(b);
            bout.nl(2);
            bout.outstr("File added to batch queue.\r\n");
            bout.print("Batch: Files - {}  Time - {}\r\n\r\n", a()->batch().size(), ctim(a()->batch().dl_time_in_secs()));
            *sent = false;
            *abort = false;
          }
        }
      }
      break;
    default:
      transfer_file(nProtocol, path, sent, &percent, true);
      break;
    }
  }
  if (!*sent && !ok) {
    if (percent == 1.0) {
      *sent = true;
    } else {
      const auto fn = path.filename().string();
      sysoplog(fmt::sprintf("Tried D/L \"%s\" %3.2f%%", fn, percent * 100.0));
    }
  }
}

void receive_file(const std::filesystem::path& path, int* received, const std::string& sfn, int dn) {
  switch (const auto prot = get_protocol(dn == -1 ? xfertype::xf_up_temp : xfertype::xf_up); prot) {
  case 0:
  case -1:
    *received = 0;
    break;
  case Protocols::kBatch:
    if (dn != -1) {
      if (a()->batch().size() >= a()->max_batch) {
        bout.nl();
        bout.outstr("No room left in batch queue.\r\n\n");
        *received = 0;
      } else {
        *received = 2;
        const BatchEntry b(sfn, dn, 0, false);
        a()->batch().AddBatch(b);
        bout.nl();
        bout.outstr("File added to batch queue.\r\n\n");
        bout.print("Batch upload: files - {}\r\n\r\n", a()->batch().numbatchul());
      }
    } else {
      bout.nl();
      bout.outstr("Can't batch upload that.\r\n\n");
    }
    break;
  default: {
    auto xferred = false;
    transfer_file(prot, path, &xferred, nullptr, false);
    *received = xferred ? 1 : 0;
  } break;
  }
}
