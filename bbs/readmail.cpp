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
#include "bbs/readmail.h"

#include "bbs/acs.h"
#include "bbs/bbs.h"
#include "bbs/bbsovl1.h"
#include "bbs/bbsutl.h"
#include "bbs/bbsutl1.h"
#include "bbs/conf.h"
#include "bbs/connect1.h"
#include "bbs/email.h"
#include "bbs/execexternal.h"
#include "bbs/extract.h"
#include "bbs/instmsg.h"
#include "bbs/message_file.h"
#include "bbs/mmkey.h"
#include "bbs/msgbase1.h"
#include "bbs/read_message.h"
#include "bbs/shortmsg.h"
#include "bbs/showfiles.h"
#include "bbs/sr.h"
#include "bbs/subacc.h"
#include "bbs/sublist.h"
#include "bbs/sysopf.h"
#include "bbs/sysoplog.h"
#include "bbs/utility.h"
#include "bbs/xfer.h"
#include "common/com.h"
#include "common/datetime.h"
#include "common/input.h"
#include "common/output.h"
#include "common/quote.h"
#include "common/workspace.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "fmt/printf.h"
#include "local_io/keycodes.h"
#include "local_io/wconstants.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/email_attachments.h"
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/msgapi/message_utils_wwiv.h"
#include "sdk/names.h"
#include "sdk/net/networks.h"
#include "sdk/status.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;
using namespace wwiv::strings;

// Implementation

bool MailList::Load(int user_number) {
  if (!Load([=](const mailrec& m) { return m.tosys == 0 && m.touser == user_number; })) {
    return false;
  }
  if (size() > MAXMAIL) {
    mail_.resize(MAXMAIL);
  }
  return true;
}

bool MailList::Load(const std::function<bool(const mailrec&)>& matches) {
  mail_.clear();
  const auto email = OpenEmailApi();
  if (!email) {
    return false;
  }
  const auto num_records = email->number_of_email_records();
  for (auto i = 0; i < num_records; i++) {
    mailrec m{};
    if (email->read_email_header(i, m) && matches(m)) {
      mail_.push_back({i, m});
    }
  }
  return true;
}

bool MailList::find(WWIVEmail& email, entry_t& e) {
  if (email.reread_email_header(e.recno, e.m)) {
    return true;
  }
  const auto num_records = email.number_of_email_records();
  for (auto i = 0; i < num_records; i++) {
    if (email.reread_email_header(i, e.m)) {
      e.recno = i;
      return true;
    }
  }
  e.recno = -1;
  return false;
}

bool MailList::read(int num, mailrec& m, const std::function<void()>& while_open) {
  open_failed_ = false;
  auto& e = at(mail_, num);
  if (e.recno < 0) {
    return false;
  }
  const auto email = OpenEmailApi();
  if (!email) {
    open_failed_ = true;
    // So that mail nobody could read isn't deleted later.
    drop(num);
    return false;
  }
  if (!find(*email, e)) {
    return false;
  }
  m = e.m;
  if (while_open) {
    while_open();
  }
  return true;
}

bool MailList::add_status(int num, uint8_t status) {
  auto& e = at(mail_, num);
  if (e.recno < 0) {
    return false;
  }
  const auto email = OpenEmailApi();
  return email && find(*email, e) && email->add_status(e.recno, e.m, status);
}

void MailList::drop(int num) { at(mail_, num).recno = -1; }

std::optional<mailrec> MailList::Delete(int num) {
  auto& e = at(mail_, num);
  if (e.recno < 0) {
    return std::nullopt;
  }
  const auto email = OpenEmailApi();
  if (!email || !find(*email, e) || !email->DeleteMessage(e.recno)) {
    return std::nullopt;
  }
  e.recno = -1;
  // DeleteMessage only updates the user's record on disk.
  // At the WFC, the current user is the sysop, but user_num may be 0.
  const auto is_current =
      e.m.touser == a()->sess().user_num() || (!a()->sess().IsUserOnline() && e.m.touser == 1);
  if (e.m.tosys == 0 && is_current && a()->user()->email_waiting() > 0) {
    a()->user()->email_waiting(a()->user()->email_waiting() - 1);
  }
  return e.m;
}

static void delete_attachment(daten_t daten, bool ask) {
  const auto fsr = EmailAttachments(a()->config()->datadir()).Remove(daten);
  if (!fsr) {
    return;
  }
  if (ask && so()) {
    bout.outstr("|#5Delete attached file? ");
    if (!bin.yesno()) {
      bout.print("\r\nOrphaned attach '{}' remains in '{}'\r\n", fsr->filename,
                 a()->GetAttachmentDirectory());
      bout.pausescr();
      return;
    }
  }
  File::Remove(FilePath(a()->GetAttachmentDirectory(), fsr->filename));
}

bool delete_mail(MailList& mail, int num, bool ask_about_file) {
  const auto deleted = mail.Delete(num);
  if (!deleted) {
    bout.outstr("\r\n|#6Unable to delete the mail.\r\n");
    return false;
  }
  // The sender may have attached the file after the user started to look at the mail.
  if (deleted->status & status_file) {
    delete_attachment(deleted->daten, ask_about_file);
  }
  return true;
}

static void purgemail(MailList& mail, int& curmail, const mailrec& m1, const slrec& sl) {
  if (m1.anony & anony_sender && (sl.ability & ability_read_email_anony) == 0) {
    bout.outstr("|#5Delete all mail to you from this user? ");
  } else {
    bout.outstr("|#5Delete all mail to you from ");
    if (m1.fromsys) {
      bout.print("#{} @{}? ", m1.fromuser, m1.fromsys);
    } else {
      if (m1.fromuser == 65535) {
        bout.outstr("Networks? ");
      } else {
        bout.print("#{}? ", m1.fromuser);
      }
    }
  }
  if (!bin.yesno()) {
    return;
  }
  for (auto i = 0; i < mail.size(); i++) {
    mailrec m{};
    auto gone = !mail.read(i, m);
    if (!gone && m.fromuser == m1.fromuser && m.fromsys == m1.fromsys) {
      bout.print("Deleting mail msg #{}\r\n", i + 1);
      gone = delete_mail(mail, i, false);
    }
    if (gone && curmail == i) {
      ++curmail;
    }
  }
}

static void add_netsubscriber(const Network& net, int network_number, int system_number) {
  if (!valid_system(system_number)) {
    system_number = 0;
  }

  bout.nl();
  bout.outstr("|#1Adding subscriber to subscriber list...\r\n\n");
  bout.outstr("|#2SubType: ");
  const auto subtype = bin.input(7, true);
  if (subtype.empty()) {
    return;
  }
  const auto fn = FilePath(net.dir, StrCat("n", subtype, ".net"));
  if (!File::Exists(fn)) {
    bout.nl();
    bout.print("|#6Subscriber file not found: {}\r\n", fn.string());
    return;
  }
  bout.nl();
  if (system_number) {
    bout.print("Add @{}.{} to subtype {}?", system_number, net.name, subtype);
  }
  if (!system_number || !bin.noyes()) {
    bout.outstr("|#2System Number: ");
    const auto s = bin.input(5, true);
    if (s.empty()) {
      return;
    }
    system_number = to_number<int>(s);
    if (!valid_system(system_number)) {
      bout.print("@{} is not a valid system in {}.\r\n\r\n", system_number, net.name);
      return;
    }
  }
  TextFile host_file(fn, "a+t");
  if (host_file.IsOpen()) {
    host_file.Write(fmt::sprintf("%u\n", system_number));
    host_file.Close();
    // TODO find replacement for autosend.exe
    if (File::Exists("autosend.exe")) {
      bout.outstr("AutoSend starter messages? ");
      if (bin.yesno()) {
        const auto autosend = FilePath(a()->bindir(), "autosend");
        const auto cmd = StrCat(autosend.string(), " ", subtype, " ", system_number, " .", network_number);
        wwiv::bbs::CommandLine cl(cmd);
        ExecuteExternalProgram(cl, EFLAG_NONE);
      }
    }
  }
}

static std::string from_name(const mailrec& m, const Network& net, const slrec& sl, int nn) {
  if (m.anony & anony_sender && (sl.ability & ability_read_email_anony) == 0) {
    return ">UNKNOWN<";
  }
  auto csne = next_system(m.fromsys);
  const std::string system_name = csne ? csne->name : "Unknown System";
  if (m.fromsys == 0) {
    if (m.fromuser == 65535) {
      if (nn != 255) {
        return net.name;
      }
    } else {
      return a()->names()->UserName(m.fromuser);
    }
  } else {
//    if (nn == 255) {
//      return fmt::format("#{} @{}.", m.fromuser, m.fromsys, net.name);
//    }
    if (auto o = readfile(&m.msg, "email")) {
      if (const auto idx = o.value().find('\r'); idx != std::string::npos) {
        const std::string from = o.value().substr(0, idx);
        if (m.fromsys == INTERNET_EMAIL_FAKE_OUTBOUND_NODE || m.fromsys == FTN_FAKE_OUTBOUND_NODE) {
          return stripcolors(from);
        }
        return fmt::format("{} {}@{}.{} ({})", stripcolors(wwiv::common::strip_to_node(from)),
                           m.fromuser, m.fromsys, net.name, system_name);
      }
    } else {
      if (ssize(a()->nets()) > 1) {
        return fmt::format("#{} @{}.{} ({})", m.fromuser, m.fromsys, net.name, system_name);
      }
    }
  }
  return fmt::format("#{} @{} ({})", m.fromuser, m.fromsys, system_name);
}

static std::tuple<Network, int> network_and_num(const mailrec& m) {
  Network net{};
  if (m.fromsys == 0 && a()->nets().empty()) {
    // Local mail doesn't need a network.
    return std::make_tuple(net, 0);
  }
  auto nn = network_number_from(&m);
  if (nn < a()->nets().size()) {
    net = a()->nets()[nn];
  } else {
    net.sysnum = static_cast<uint16_t>(-1);
    net.type = network_type_t::unknown;
    net.name = fmt::format("<net #{}>", nn);
    nn = 255;
  }
  return std::make_tuple(net, nn);
}

// The short message that tells the sender that their mail was read.
static std::string read_your_mail_message(const mailrec& m) {
  std::string name = a()->names()->UserName(a()->sess().user_num(), a()->current_net().sysnum);
  if (m.fromsys != 0) {
    name = StrCat(a()->network_name(), ": ", name);
  }
  if (m.anony & anony_receiver) {
    name = ">UNKNOWN<";
  }
  return StrCat(name, " read your mail on ", fulldate());
}

// Returns true if the mail was forwarded.
static bool forward_mail(MailList& mail, int curmail, mailrec& m, int nn) {
  bout.outstr("|#2Forward to: ");
  auto [un, sn] = parse_email_info(fixup_user_entered_email(bin.input(75)));
  if (!un && !sn) {
    return false;
  }
  if (ForwardMessage(&un, &sn)) {
    bout.outstr("Mail forwarded.\r\n");
  }
  if (un == a()->sess().user_num() && sn == 0 && !cs()) {
    bout.outstr("Can't forward to yourself.\r\n");
    un = 0;
  }
  if (!un && !sn) {
    return false;
  }
  std::string fwd_email_name;
  if (sn) {
    if (sn == 1 && un == 0 && a()->current_net().type == network_type_t::internet) {
      fwd_email_name = a()->net_email_name;
    } else {
      const auto netname = size_int(a()->nets()) > 1 ? a()->network_name() : "";
      fwd_email_name = username_system_net_as_string(un, a()->net_email_name, sn, netname);
    }
  } else {
    set_net_num(nn);
    fwd_email_name = a()->names()->UserName(un, a()->current_net().sysnum);
  }
  if (!ok_to_mail(un, sn, false)) {
    return false;
  }
  bout.print("|#5Forward to {}? ", fwd_email_name);
  if (!bin.yesno()) {
    return false;
  }
  if (!mail.read(curmail, m)) {
    bout.outstr("\r\nMail got deleted.\r\n\n");
    return false;
  }
  bout.outstr("|#5Delete this message? ");
  const auto delete_original = bin.yesno();
  const auto fwd_user_name =
      a()->names()->UserName(a()->sess().user_num(), a()->current_net().sysnum);
  // The forwarded mail always gets its own copy of the text. The original isn't changed, and is
  // deleted only once the forward has been sent.
  auto copy = m.msg;
  auto o = readfile(&m.msg, "email");
  if (o) {
    auto& text = o.value();
    while (!text.empty() && text.back() == wwiv::local::io::CZ) {
      text.pop_back();
    }
    text += fmt::format("\r\nForwarded to {} from {}.\r\n", fwd_email_name, fwd_user_name);
    text.push_back(wwiv::local::io::CZ);
  }
  if (!o || !savefile(o.value(), &copy, "email")) {
    bout.outstr("|#6Unable to copy the message, so it was not forwarded.\r\n");
    return false;
  }

  const auto net_num = a()->net_num();
  bout.outstr("Forwarding: ");
  ::EmailData email;
  email.title = m.title;
  email.msg = &copy;
  email.anony = m.anony;
  email.user_number = un;
  email.system_number = sn;
  email.an = true;
  email.forwarded_code = delete_original ? 1 : 0; // this looks totally wrong to me...
  email.silent_mode = false;
  email.from_network_number = net_num;
  if (nn == net_num) {
    email.from_user = m.fromuser;
    email.from_system = m.fromsys ? m.fromsys : a()->current_net().sysnum;
  } else {
    email.set_from_user(a()->sess().user_num());
    email.from_system = a()->current_net().sysnum;
  }
  const auto sent = sendout_email(email);
  if (!sent || sn != 0) {
    // Only a local mail keeps using the copy. A network mail has its text in the packet.
    remove_link(&copy, "email");
  }
  if (!sent) {
    bout.outstr("|#6The mail was not forwarded.\r\n");
    return false;
  }
  if (delete_original) {
    delete_mail(mail, curmail, true);
  }
  if (!(m.status & status_source_verified) && nn != 255) {
    set_net_num(nn);
    const auto net = a()->current_net();
    ssm(m.fromuser, m.fromsys, &net)
        << StrCat(fwd_user_name, " forwarded your mail to ", fwd_email_name);
    set_net_num(net_num);
  }
  return true;
}

static std::string source_verified_text(const mailrec& m) {
  if (!(m.status & status_source_verified)) {
    return {};
  }
  const int sv_type = source_verfied_type(&m);
  if (sv_type == 0) {
    return "Source Verified (unknown type)";
  }
  auto s = StrCat("Source Verified Type ", sv_type);
  if (sv_type == 1) {
    s += " (From NC)";
  } else if (sv_type > 256 && sv_type < 512) {
    s += StrCat(" (From GC-", sv_type - 256, ")");
  }
  return s;
}

void readmail(bool newmail_only) {
  int i1, curmail = 0;
  bool done;
  mailrec m{};
  char ch;
  filestatusrec fsr{};

  bool next = false, abort = false;
  write_inst(INST_LOC_RMAIL, 0, INST_FLAGS_NONE);
  auto sl = a()->config()->sl(a()->sess().effective_sl());
  MailList mail;
  if (!mail.Load(a()->sess().user_num())) {
    bout.outstr("\r\n\nNo mail file exists!\r\n\n");
    return;
  }
  const auto mw = mail.size();
  a()->user()->email_waiting(mw);
  if (mail.empty()) {
    bout.outstr("\r\n\n|#3You have no mail.\r\n\n");
    return;
  }
  if (mw > 1) {
    auto first_new = -1;
    bout.outstr("\r\n\n|#2You have mail from:\r\n");
    std::string box = okansi() ? "\xDA\xC0\xBF\xD9\xC4\xB3" : "++++-|";
//   0  upperleft 1 lowerleft 2 upperright 3 lowerright 4 = - 5 = |"
    bout.print("|#7\xDA{}\xBF\r\n", std::string(a()->user()->screen_width() - 3, box[4]));
    for (auto i = 0; i < mw && !abort; i++) {
      if (!mail.read(i, m)) {
        continue;
      }
      if (!(m.status & status_seen) && first_new < 0) {
        first_new = i;
      }
      if (newmail_only && (m.status & status_seen)) {
        continue;
      }

      auto [net, nn] = network_and_num(m);
      set_net_num(nn);
      const auto current_line =
          fmt::format("|#7{}|#2{:>3}{}|#1{:<45.45}|#7{} |#1{:<25.25} |#7{}", box[5], i + 1, (m.status & status_seen ? " " : "|#3*"),
                      from_name(m, net, sl, nn), box[5], stripcolors(m.title),box[5]);
      bout.bpla(current_line, &abort);
    }
    bout.print("|#7\xC0{}\xD9\r\n", std::string(a()->user()->screen_width() - 3, box[4]));
//    bout.print("|#9{}\r\n", std::string(a()->user()->screen_width() - 1, '-'));
    bout.outstr("|#9(|#2Q|#9=|#2Quit|#9, |#2Enter|#9=|#2First Message|#9) \r\n");
    bout.outstr("|#9Enter message number: ");
    if (newmail_only && first_new >= 0) {
      curmail = first_new;
    }
    const auto res = bin.input_number_hotkey(curmail + 1, {'Q'}, 1, mw, true);
    if (res.key == 'Q') {
      // input_number_hotkey() does not echo the hotkey or move to a new line,
      // so end the prompt line before returning to the menu.
      bout.nl();
      return;
    }
    if (res.num > 0 && res.num <= mw) {
      curmail = static_cast<int>(res.num) - 1;
    }
  }
  done = false;

  do {
    bool okmail;
    auto attach_exists = false;
    abort = false;
    bout.nl(2);
    next = false;

    if (!mail.read(curmail, m)) {
      bout.outstr(">>> MAIL DELETED <<<");
      okmail = false;
      bout.nl(3);
    } else {
      strcpy(a()->sess().irt_, m.title);
      abort = false;
      auto readit  = ((ability_read_email_anony & sl.ability) != 0);
      okmail = true;
      if (m.fromsys && !m.fromuser) {
        grab_user_name(&(m.msg), "email", network_number_from(&m));
      } else {
        a()->net_email_name.clear();
      }
      auto [net, nn] = network_and_num(m);
      set_net_num(nn);
      int nFromSystem = 0;
      int nFromUser = 0;
      if (nn != 255) {
        nFromSystem = m.fromsys;
        nFromUser = m.fromuser;
      }
      if (!abort) {
        // read_type2_message will parse out the title and other fields of the
        // message, including sender name (which is all we have for FTN messages).
        // We need to get the full header before that and pass it into this
        // method to display it.

        auto o = read_type2_message(&m.msg, m.anony & 0x0f, readit ? true : false, "email",
                                    nFromSystem, nFromUser);
        if (!o) {
          // Leave it unread, so it stays in the new mail list.
          bout.outstr("\r\n|#6Unable to read this message.\r\n");
        } else {
          auto& msg = o.value();

          msg.message_area = "Personal E-Mail";
          msg.title = m.title;
          msg.source_verified = source_verified_text(m);
          msg.message_number = curmail + 1;
          msg.total_messages = mw;
          // We set this to false since we do *not* want to use the
          // command handling from the full screen reader.
          msg.use_msg_command_handler = false;
          if (a()->current_net().type == network_type_t::ftn) {
            // Set email name to be the to address.
            // This is also done above in grab_user_name, but we should stop using
            // a()->net_email_name
            a()->net_email_name = msg.from_user_name;
          }
          int fake_msgno = -1;
          display_type2_message(fake_msgno, msg, &next);
          if (!(m.status & status_seen)) {
            mail.add_status(curmail, status_seen);
          }
        }
      }
      attach_exists = false;
      if (m.status & status_file) {
        if (const auto o = EmailAttachments(a()->config()->datadir()).find(m.daten)) {
          fsr = *o;
          if (File::Exists(FilePath(a()->GetAttachmentDirectory(), fsr.filename))) {
            bout.print("'T' to download attached file \"{}\" ({} bytes).\r\n", fsr.filename,
                       fsr.numbytes);
            attach_exists = true;
          } else {
            bout.print("Attached file \"{}\" ({} bytes) is missing!\r\n", fsr.filename,
                       fsr.numbytes);
          }
        } else {
          bout.outstr("File attached but attachment data missing.  Alert sysop!\r\n");
        }
      }
    }

    do {
      char mnu[81];
      std::string allowable;
      write_inst(INST_LOC_RMAIL, 0, INST_FLAGS_NONE);
      auto [net, nn] = network_and_num(m);
      set_net_num(nn);
      i1 = 1;
      if (!a()->HasConfigFlag(OP_FLAGS_MAIL_PROMPT)) {
        strcpy(mnu, EMAIL_NOEXT);
        bout.outstr("|#2Mail {?} : ");
      }
      if (so()) {
        strcpy(mnu, SY_EMAIL_NOEXT);
        if (a()->HasConfigFlag(OP_FLAGS_MAIL_PROMPT)) {
          bout.outstr("|#2Mail |#7{|#1QSRIDAF?-+GEMZPVUOLCNY@|#7} |#2: ");
        }
        allowable = "QSRIDAF?-+GEMZPVUOLCNY@";
      } else {
        if (cs()) {
          strcpy(mnu, CS_EMAIL_NOEXT);
          if (a()->HasConfigFlag(OP_FLAGS_MAIL_PROMPT)) {
            bout.outstr("|#2Mail |#7{|#1QSRIDAF?-+GZPVUOCY@|#7} |#2: ");
          }
          allowable = "QSRIDAF?-+GZPVUOCY@";
        } else {
          if (!okmail) {
            strcpy(mnu, RS_EMAIL_NOEXT);
            if (a()->HasConfigFlag(OP_FLAGS_MAIL_PROMPT)) {
              bout.outstr("|#2Mail |#7{|#1QI?-+GY|#7} |#2: ");
            }
            allowable = "QI?-+G";
          } else {
            strcpy(mnu, EMAIL_NOEXT);
            if (a()->HasConfigFlag(OP_FLAGS_MAIL_PROMPT)) {
              bout.outstr("|#2Mail |#7{|#1QSRIDAF?+-GY@|#7} |#2: ");
            }
            allowable = "QSRIDAF?-+GY@";
          }
        }
      }
      if ((m.status & status_file) && attach_exists) {
        if (a()->HasConfigFlag(OP_FLAGS_MAIL_PROMPT)) {
          bout.outstr("\b\b|#7{|#1T|#7} |#2: |#0");
        }
        allowable += "T";
      }
      ch = onek(allowable);
      if (okmail && !mail.read(curmail, m)) {
        bout.outstr("\r\nMail got deleted.\r\n\n");
        ch = 'R';
      }
      switch (ch) {
        int num_mail1;
        int num_mail;
      case 'T': {
        bout.nl();
        auto fn = FilePath(a()->GetAttachmentDirectory(), fsr.filename);
        bool sentt;
        bool abortt;
        send_file(fn.string(), &sentt, &abortt, fsr.filename, -1, fsr.numbytes);
        if (sentt) {
          bout.outstr("\r\nAttached file sent.\r\n");
          sysoplog(fmt::sprintf("Downloaded %ldk of attached file %s.",
                                     (fsr.numbytes + 1023) / 1024, fsr.filename));
        } else {
          bout.outstr("\r\nAttached file not completely sent.\r\n");
          sysoplog(fmt::sprintf("Tried to download attached file %s.", fsr.filename));
        }
        bout.nl();
      } break;
      case 'N':
        if (m.fromuser == 1) {
          add_netsubscriber(net, nn, m.fromsys);
        } else {
          add_netsubscriber(net, nn, 0);
        }
        break;
      case 'E':
        if (so() && okmail) {
          if (auto o = readfile(&(m.msg), "email")) {
            auto b = o.value();
            extract_out(b, m.title);
          }
        }
        i1 = 0;
        break;
      case 'Q':
        done = true;
        break;
      case 'O': {
        if (cs() && okmail && m.fromuser != 65535 && nn != 255) {
          const auto gfilesdir = a()->config()->gfilesdir().string();
          show_files("*.frm", gfilesdir.c_str());
          bout.outstr("|#2Which form letter: ");
          const auto user_input = bin.input_filename("", 8);
          if (user_input.empty()) {
            break;
          }
          auto fn = FilePath(a()->config()->gfilesdir(), StrCat(user_input, ".frm"));
          if (!File::Exists(fn)) {
            fn = FilePath(a()->config()->gfilesdir(), StrCat("form", user_input, ".msg"));
          }
          if (File::Exists(fn)) {
            LoadFileIntoWorkspace(a()->context(), fn, true);
            num_mail = a()->user()->feedback_sent() + a()->user()->email_sent() +
                       a()->user()->email_net();
            clear_quotes(a()->sess());
            if (m.fromuser != 65535) {
              email(m.title, m.fromuser, m.fromsys, false, m.anony);
            }
            num_mail1 = static_cast<long>(a()->user()->feedback_sent()) +
                        static_cast<long>(a()->user()->email_sent()) +
                        static_cast<long>(a()->user()->email_net());
            if (num_mail != num_mail1) {
              if (!(m.status & status_source_verified)) {
                ssm(m.fromuser, m.fromsys, &net) << read_your_mail_message(m);
              }
              delete_mail(mail, curmail, false);
              ++curmail;
              if (curmail >= mw) {
                done = true;
              }
            } else {
              // need instance
              File::Remove(FilePath(a()->sess().dirs().temp_directory(), INPUT_MSG));
            }
          } else {
            bout.outstr("\r\nFile not found.\r\n\n");
            i1 = 0;
          }
        }
      } break;
      case 'G': {
        bout.print("|#2Go to which (1-{}) ? |#0", mw);
        auto user_input = bin.input(3);
        i1 = to_number<int>(user_input);
        if (i1 > 0 && i1 <= mw) {
          curmail = i1 - 1;
          i1 = 1;
        } else {
          i1 = 0;
        }
      } break;
      case 'I':
      case '+':
        ++curmail;
        if (curmail >= mw) {
          done = true;
        }
        break;
      case '-':
        if (curmail) {
          --curmail;
        }
        break;
      case 'R':
        break;
      case '?':
        bout.printfile(mnu);
        i1 = 0;
        break;
      case 'M':
        if (!okmail) {
          break;
        }
        if (so()) {
          if (!a()->sess().IsUserOnline()) {
            a()->set_current_user_sub_num(0);
            a()->sess().SetCurrentReadMessageArea(0);
            a()->sess().set_current_user_sub_conf_num(0);
          }
          tmp_disable_conf(true);
          bout.nl();
          std::string ss1;
          do {
            bout.outstr("|#2Move to which sub? ");
            ss1 = mmkey(MMKeyAreaType::subs);
            if (ss1[0] == '?') {
              old_sublist();
            }
          } while ((!a()->sess().hangup()) && (ss1[0] == '?'));
          auto i = -1;
          if ((ss1[0] == 0) || a()->sess().hangup()) {
            i1 = 0;
            bout.nl();
            tmp_disable_conf(false);
            break;
          }
          for (i1 = 0; i1 < size_int(a()->usub); i1++) {
            if (ss1 == a()->usub[i1].keys) {
              i = i1;
            }
          }
          if (i != -1) {
            const auto& sub = a()->subs().sub(a()->usub[i].subnum);
            if (!wwiv::bbs::check_acs(sub.post_acs)) {
              bout.outstr("\r\nSorry, you don't have post access on that sub.\r\n\n");
              i = -1;
            }
          }
          if (i != -1) {
            auto o = readfile(&(m.msg), "email");
            if (!o) {
              tmp_disable_conf(false);
              break;
            }
            const auto& b = o.value();

            postrec p{};
            strcpy(p.title, m.title);
            p.anony = m.anony;
            p.ownersys = m.fromsys;
            a()->SetNumMessagesInCurrentMessageArea(p.owneruser);
            p.owneruser = static_cast<uint16_t>(a()->sess().user_num());
            p.msg = m.msg;
            p.daten = m.daten;
            p.status = 0;

            iscan(i);
            open_sub(true);
            if (!a()->current_sub().nets.empty()) {
              p.status |= status_pending_net;
            }
            p.msg.storage_type = static_cast<uint8_t>(a()->current_sub().storage_type);
            if (!savefile(b, &(p.msg), a()->current_sub().filename)) {
              bout.outstr("\r\n|#6Unable to save the message to that sub.\r\n\n");
              close_sub();
              tmp_disable_conf(false);
              iscan(a()->current_user_sub_num());
              break;
            }
            a()->status_manager()->Run([&](Status& status) {
              p.qscan = status.next_qscanptr();
            });
            if (a()->GetNumMessagesInCurrentMessageArea() >= a()->current_sub().maxmsgs) {
              int i2;
              i1 = 1;
              i2 = 0;
              while (i2 == 0 && i1 <= a()->GetNumMessagesInCurrentMessageArea()) {
                if ((get_post(i1)->status & status_no_delete) == 0) {
                  i2 = i1;
                }
                ++i1;
              }
              if (i2 == 0) {
                i2 = 1;
              }
              delete_message(i2);
            }
            add_post(&p);
            a()->status_manager()->Run([&](Status& status) {
              status.increment_msgs_today();
              status.IncrementNumLocalPosts();
            });
            close_sub();
            tmp_disable_conf(false);
            iscan(a()->current_user_sub_num());
            bout.outstr("\r\n\n|#9Message moved.\r\n\n");
            auto temp_num_msgs = a()->GetNumMessagesInCurrentMessageArea();
            resynch(&temp_num_msgs, &p);
            a()->SetNumMessagesInCurrentMessageArea(temp_num_msgs);
          } else {
            tmp_disable_conf(false);
          }
        } break;
      case 'D':
        if (!okmail) {
          break;
        }
        bout.outstr("|#5Delete this message? ");
        if (!bin.noyes()) {
          break;
        }
        if (!(m.status & status_source_verified) && nn != 255) {
          ssm(m.fromuser, m.fromsys, &net) << read_your_mail_message(m);
        }
        [[fallthrough]];
      case 'Z':
        if (!okmail) {
          break;
        }
        delete_mail(mail, curmail, false);
        ++curmail;
        if (curmail >= mw) {
          done = true;
        }
        break;
      case 'P':
        if (!okmail) {
          break;
        }
        purgemail(mail, curmail, m, sl);
        if (curmail >= mw) {
          done = true;
        }
        break;
      case 'F': {
        if (!okmail) {
          break;
        }
        if (m.status & status_multimail) {
          bout.outstr("\r\nCan't forward multimail.\r\n\n");
          break;
        }
        bout.nl(2);
        if (okfsed() && a()->user()->auto_quote()) {
          // TODO: optimize this since we also call readfile in grab_user_name
          auto reply_to_name = grab_user_name(&(m.msg), "email", network_number_from(&m));
          if (auto o = readfile(&(m.msg), "email")) {
            auto_quote(o.value(), reply_to_name, quote_date_format_t::forward, m.daten,
                       a()->context());
            send_email();
          }
          break;
        }

        if (forward_mail(mail, curmail, m, nn)) {
          ++curmail;
          if (curmail >= mw) {
            done = true;
          }
        }
      } break;
      case 'A':
      case 'S':
      case '@': {
        if (!okmail) {
          break;
        }
        num_mail = static_cast<long>(a()->user()->feedback_sent()) +
                   static_cast<long>(a()->user()->email_sent()) +
                   static_cast<long>(a()->user()->email_net());
        if (nn == 255) {
          bout.outstr("|#6Deleted network.\r\n");
          i1 = 0;
          break;
        }
        if (m.fromuser != 65535) {
          std::string reply_to_name;
          // TODO: optimize this since we also call readfile in grab_user_name
          reply_to_name = grab_user_name(&(m.msg), "email", network_number_from(&m));
          if (auto o = readfile(&(m.msg), "email")) {
            if (okfsed() && a()->user()->auto_quote()) {
              // used to be 1 or 2 depending on s[0] == '@', but
              // that's allowable now and @ was never in the beginning.
              auto_quote(o.value(), reply_to_name, quote_date_format_t::email, m.daten,
                         a()->context());
            }
            grab_quotes(o.value(), reply_to_name, a()->context());
          }

          if (ch == '@') {
            bout.outstr("\r\n|#9Enter user name or number:\r\n:");
            auto user_email = fixup_user_entered_email(bin.input(75, true));
            auto [un, sy] = parse_email_info(user_email);
            if (un || sy) {
              email("", un, sy, false, 0);
            }
          } else {
            email("", m.fromuser, m.fromsys, false, m.anony);
          }
          clear_quotes(a()->sess());
        }
        num_mail1 = static_cast<long>(a()->user()->feedback_sent()) +
                    static_cast<long>(a()->user()->email_sent()) +
                    static_cast<long>(a()->user()->email_net());
        if (ch == 'A' || ch == '@') {
          if (num_mail != num_mail1) {
            if (!(m.status & status_source_verified)) {
              ssm(m.fromuser, m.fromsys, &net) << read_your_mail_message(m);
            }
            delete_mail(mail, curmail, true);
            ++curmail;
            if (curmail >= mw) {
              done = true;
            }
          } else {
            bout.outstr("\r\nNo mail sent.\r\n\n");
            i1 = 0;
          }
        } else {
          if (num_mail != num_mail1) {
            if (!(m.status & status_replied)) {
              mail.add_status(curmail, status_replied);
            }
            ++curmail;
            if (curmail >= mw) {
              done = true;
            }
          }
        }
      } break;
      case 'U':
      case 'V':
      case 'C':
        if (!okmail) {
          break;
        }
        if (m.fromsys == 0 && cs() && m.fromuser != 65535) {
          if (ch == 'V') {
            valuser(m.fromuser);
          }
        } else if (cs()) {
          bout.outstr("\r\nMail from another system.\r\n\n");
        }
        i1 = 0;
        break;
      case 'L': {
        if (!so()) {
          break;
        }
        bout.outstr("\r\n|#2Filename: ");
        auto fileName = bin.input_path(50);
        if (!fileName.empty()) {
          bout.nl();
          bout.outstr("|#5Allow editing? ");
          if (bin.yesno()) {
            bout.nl();
            LoadFileIntoWorkspace(a()->context(), fileName, false);
          } else {
            bout.nl();
            LoadFileIntoWorkspace(a()->context(), fileName, true);
          }
        }
      } break;
      case 'Y': // Add from here
        if (okmail) {
          auto o = readfile(&(m.msg), "email");
          if (!o) {
            break;
          }
          auto b = o.value();
          bout.outstr("E-mail download -\r\n\n|#2Filename: ");
          auto downloadFileName = bin.input(12);
          if (!okfn(downloadFileName)) {
            break;
          }
          const auto fn = FilePath(a()->sess().dirs().temp_directory(), downloadFileName);
          File::Remove(fn);
          TextFile tf(fn, "w");
          tf.Write(b);
          tf.Close();
          bool bSent;
          bool bAbort;
          send_file(fn.string(), &bSent, &bAbort, fn.string(), -1, ssize(b));
          if (bSent) {
            bout.outstr("E-mail download successful.\r\n");
            sysoplog("Downloaded E-mail");
          } else {
            bout.outstr("E-mail download aborted.\r\n");
          }
        }
        break;
      }
    } while (!i1 && !a()->sess().hangup());
  } while (!a()->sess().hangup() && !done);
}

int check_new_mail(int user_number) {
  const auto email = OpenEmailApi();
  if (!email) {
    return 0;
  }
  auto new_messages = 0;
  const auto num_records = email->number_of_email_records();
  for (auto i = 0; i < num_records; i++) {
    mailrec m{};
    if (email->read_email_header(i, m) && m.tosys == 0 && m.touser == user_number &&
        !(m.status & status_seen)) {
      ++new_messages;
    }
  }
  return new_messages;
}
