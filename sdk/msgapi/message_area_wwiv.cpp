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
#include "sdk/msgapi/message_area_wwiv.h"

#include "core/datafile.h"
#include "core/datetime.h"
#include "core/file.h"
#include "core/log.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/version.h"
#include "fmt/format.h"
#include "fmt/printf.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/ssm.h"
#include "sdk/usermanager.h"
#include "sdk/vardec.h"
#include "sdk/msgapi/message_api_wwiv.h"
#include "sdk/net/packets.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace wwiv::sdk::msgapi {

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::stl;
using namespace wwiv::strings;

constexpr char CD = 4;
constexpr char CZ = 26;

static bool WriteHeader(DataFile<postrec>& file, const WWIVMessageAreaHeader& header) {
  auto p = header.header();
  // Increment the mod_count every time we write the header.
  p.mod_count++;
  return file.Write(0, reinterpret_cast<const postrec*>(&p));
}

static std::unique_ptr<WWIVMessageAreaHeader> ReadHeader(DataFile<postrec>& file) {
  subfile_header_t raw_header{};
  if (!file.Read(0, reinterpret_cast<postrec*>(&raw_header))) {
    // Invalid header.
    auto header = std::make_unique<WWIVMessageAreaHeader>(0, 0);
    header->set_initialized(false);
    return header;
  }
  if (raw_header.active_message_count > file.number_of_records()) {
    VLOG(1) << "Header claims too many messages, raw_header.active_message_count("
            << raw_header.active_message_count << ") > file.number_of_records("
            << file.number_of_records() << ")";
    raw_header.active_message_count = static_cast<uint16_t>(file.number_of_records());
  }

  if (strncmp(raw_header.signature, "WWIV\x1A", 5) != 0) {
    VLOG(3) << "Missing 5.x header on sub: " << file.file();
    const auto saved_count = raw_header.active_message_count;
    memset(&raw_header, 0, sizeof(subfile_header_t));
    // We don't have a modern header. Create one now. Next write
    // from here will have it.
    to_char_array(raw_header.signature, "WWIV\x1A");
    raw_header.active_message_count = saved_count;
    raw_header.revision = 1;
    raw_header.wwiv_version = wwiv_config_version();
    raw_header.daten_created = DateTime::now().to_daten_t();
  }

  return std::make_unique<WWIVMessageAreaHeader>(raw_header);
}


WWIVMessageAreaHeader::WWIVMessageAreaHeader(int ver, uint32_t num_messages)
    : header_(subfile_header_t()) {
  to_char_array(header_.signature, "WWIV\x1A");
  header_.revision = 1;
  header_.wwiv_version = static_cast<uint16_t>(ver);
  header_.daten_created = DateTime::now().to_daten_t();
  header_.active_message_count = static_cast<uint16_t>(num_messages);
}

WWIVMessageArea::WWIVMessageArea(WWIVMessageApi* api, const subboard_t& sub,
                                 std::filesystem::path sub_filename,
                                 std::filesystem::path text_filename, int subnum,
                                 std::vector<Network> net_networks)
    : MessageArea(api), Type2Text(std::move(text_filename)), wwiv_api_(api), sub_(sub),
      sub_filename_(std::move(sub_filename)), header_{}, net_networks_(std::move(net_networks)),
      last_read_(api, subnum) {
  DataFile<postrec> subfile(sub_filename_, File::modeBinary | File::modeReadOnly);
  if (!subfile) {
    // TODO: throw exception
  } else {
    const auto h = ReadHeader(subfile);
    header_ = h->raw_header();
  }
  open_ = true;
}

WWIVMessageArea::~WWIVMessageArea() { WWIVMessageArea::Close(); }

bool WWIVMessageArea::Close() {
  open_ = false;
  return true;
}

bool WWIVMessageArea::Lock() { return false; }

bool WWIVMessageArea::Unlock() { return false; }

std::unique_ptr<MessageAreaHeader> WWIVMessageArea::ReadMessageAreaHeader() {
  DataFile<postrec> sub(sub_filename_);
  auto h = ReadHeader(sub);
  header_ = h->raw_header();
  return h;
}

void WWIVMessageArea::WriteMessageAreaHeader(const MessageAreaHeader&) {
  // Not implemented on wwiv.
}

int WWIVMessageArea::FindUserMessages(const std::string&) {
  // Not implemented on wwiv.
  return 0;
}

// The number of messages in the open sub file.
static int CountMessages(DataFile<postrec>& sub) {
  const auto file_num_records = static_cast<int>(sub.number_of_records());
  const auto wwiv_header = ReadHeader(sub);
  if (!wwiv_header->initialized()) {
    // TODO: throw exception
    // This is an invalid header.
    return 0;
  }
  const int msgs = wwiv_header->active_message_count();
  if (msgs > file_num_records) {
    LOG(ERROR) << "Mismatch between header: " << msgs << " and filesize: " << file_num_records;
    return std::min(msgs, file_num_records);
  }
  return msgs;
}

int WWIVMessageArea::number_of_messages() const {
  DataFile<postrec> sub(sub_filename_);
  if (!sub) {
    // TODO: throw exception
    return 0;
  }
  return CountMessages(sub);
}

std::optional<wwiv_parsed_text_fieds> WWIVMessageArea::ParseMessageText(const postrec& header,
                                                                        int message_number) {

  // Some of the message header information ends up in the text.
  // line1: From username (i.e. rushfan #1 @5161)
  // line2: Date (again, same as daten but is formatted by the sender)
  // optional lines:
  // RE: Title (title this is a reply to, mostly redundant since the title will contain it too)
  // BY: Author (author of the post this is a reply to, could be considered the "to" person for this
  // message. ^DControl Lines (we have many) ^D# (0 = network, >0 = tag lines)

  auto o = readfile(header.msg);
  if (!o) {
    return std::nullopt;
  }
  const auto& raw_text = o.value();

  wwiv_parsed_text_fieds r;
  // Use the 3 arg form of split string so we don't strip blank lines.
  auto lines = SplitString(raw_text, "\n", false);
  auto it = std::begin(lines);
  if (it == std::end(lines)) {
    VLOG(1) << "Malformed message(1) #" << message_number << "; title: '" << header.title << "' "
            << static_cast<int>(header.owneruser) << "@" << static_cast<int>(header.ownersys);
    return {r};
  }

  r.from_username = StringTrim(*it++);
  if (it == lines.end()) {
    VLOG(1) << "Malformed message(2) #" << message_number << "; title: '" << header.title << "' "
            << static_cast<int>(header.owneruser) << "@" << static_cast<int>(header.ownersys);
    return {r};
  }

  r.date = StringTrim(*it++);
  if (it == std::end(lines)) {
    VLOG(1) << "Malformed message(3) #" << message_number << "; title: '" << header.title << "' "
            << static_cast<int>(header.owneruser) << "@" << static_cast<int>(header.ownersys);
    return {r};
  }

  // Like the BBS's reader (read_type2_message), skip the line endings that
  // follow the date line. A line of spaces or tabs is text, not a line ending.
  while (it != std::end(lines) && it->find_first_not_of('\r') == std::string::npos) {
    ++it;
  }
  for (; it != std::end(lines); ++it) {
    auto line = StringTrim(*it);
    if (!line.empty() && line.front() == CD) {
      r.text += line;
      r.text += "\r\n";
    } else if (line.starts_with("RE:")) {
      r.in_reply_to = StringTrim(line.substr(3));
    } else if (line.starts_with("BY:")) {
      r.to = StringTrim(line.substr(3));
    } else {
      // No more special lines, the rest is just text. Keep it as the BBS's
      // reader shows it: blank lines, leading and trailing spaces
      // (paragraphs, quotes, ASCII art) stay; only the line endings and
      // anything after the control-Z that ends the text go.
      for (; it != std::end(lines); ++it) {
        auto text_line = *it;
        // The text ends at a control-Z.
        const auto cz_pos = text_line.find(CZ);
        const auto at_end = cz_pos != std::string::npos;
        if (at_end) {
          text_line.resize(cz_pos);
        }
        // Trim all remaining nulls.
        const auto null_pos = text_line.find(static_cast<char>(0));
        if (null_pos != std::string::npos) {
          text_line.resize(null_pos);
        }
        if (!text_line.empty() && text_line.back() == '\r') {
          text_line.pop_back();
        }
        // A control-Z at the start of a line ends the text without adding a
        // line.
        if (!at_end || !text_line.empty()) {
          r.text += text_line;
          r.text += "\r\n";
        }
        if (at_end) {
          break;
        }
      }
      break;
    }
  }
  return {r};
}

std::optional<Message> WWIVMessageArea::ReadMessage(int message_number) {
  if (message_number < 1) {
    return std::nullopt;
  }
  // One open of the sub file for both the count and the header.
  DataFile<postrec> sub(sub_filename_);
  if (!sub) {
    // TODO: throw exception
    return std::nullopt;
  }
  if (message_number > CountMessages(sub)) {
    return std::nullopt;
  }
  postrec header{};
  sub.Read(message_number, &header);
  if (header.msg.storage_type != 2) {
    // We only support type-2 on the WWIV API.
    return std::nullopt;
  }

  if (const auto o = ParseMessageText(header, message_number)) {
    const auto& r = o.value();
    return Message(
        MessageHeader(header, r.from_username, r.to, r.in_reply_to, api_),
        r.text);
  }
  return std::nullopt;
}

std::optional<MessageHeader> WWIVMessageArea::ReadMessageHeader(int message_number) {
  auto msg = ReadMessage(message_number);
  if (!msg) {
    return std::nullopt;
  }
  return msg->header();
}

std::optional<MessageText> WWIVMessageArea::ReadMessageText(int message_number) {
  auto msg = ReadMessage(message_number);
  if (!msg) {
    return std::nullopt;
  }
  return msg->text();
}

static uint32_t next_qscan_value_and_increment_post(const std::filesystem::path& bbsdir) {
  statusrec_t statusrec{};
  const Config config(bbsdir);
  if (!config.IsInitialized()) {
    LOG(ERROR) << "Unable to load CONFIG.DAT.";
    return 1;
  }
  DataFile<statusrec_t> file(FilePath(config.datadir(), STATUS_DAT),
                             File::modeBinary | File::modeReadWrite);
  if (!file) {
    return 0;
  }
  if (!file.Read(0, &statusrec)) {
    return 0;
  }
  const auto next_qscan = statusrec.qscanptr++;
  ++statusrec.msgposttoday;
  if (!file.Write(0, &statusrec)) {
    return 0;
  }
  return next_qscan;
}

/**
 * Deletes all excess messages in an area, depending on the
 * overflow strategy set on the API.
 *
 * Note: This should be called by AddMessage *after* posting a new
 * message successful, since there's no sense in deleting a post if
 * adding a new one has not succeeded.
 *
 * Returns the number of messages deleted.
 */
int WWIVMessageArea::DeleteExcess() {
  if (api_->options().overflow_strategy == OverflowStrategy::delete_none) {
    LOG(INFO) << "overflow_strategy is delete_none. Not deleting overflow messages";
    return 0;
  }

  int result = 0;
  auto done = false;
  while (!done) {
    if (api_->options().overflow_strategy == OverflowStrategy::delete_one) {
      LOG(INFO) << "overflow_strategy is delete_one.";
      done = true;
    }
    if (const auto num = number_of_messages(); num <= max_messages()) {
      VLOG(1) << "No overflow messages. " << num << " <= " << max_messages();
      return result;
    }
    int i = 1;
    int dm = 0;
    while (i <= number_of_messages()) {
      const auto pp = ReadMessageHeader(i);
      if (!pp) {
        break;
      }
      if (!pp->locked()) {
        dm = i;
        break;
      }
      ++i;
    }
    if (dm == 0) {
      LOG(INFO) << "DeleteExcess: No message to delete.";
      return result;
    }
    if (!DeleteMessage(dm)) {
      LOG(WARNING) << "DeleteExcess: Failed to delete message #" << dm;
      return result;
    }
    VLOG(1) << "DeleteExcess: Deleted message #" << dm;
    ++result;
  }
  return result;
}

// The BBS only looks at the last 28 posts for one waiting on network
// validation, so do the same.
static constexpr int kPendingNetworkPostsToCheck = 28;

bool WWIVMessageArea::HasPendingNetworkPost() const {
  DataFile<postrec> sub(sub_filename_);
  if (!sub) {
    return false;
  }
  const auto num_messages = CountMessages(sub);
  for (auto i = num_messages; i >= 1 && i > num_messages - kPendingNetworkPostsToCheck; i--) {
    postrec p{};
    if (sub.Read(i, &p) && (p.status & status_pending_net)) {
      return true;
    }
  }
  return false;
}

static bool has_network_type(const std::vector<subboard_network_data_t>& sub_nets,
                             const std::vector<Network>& nets, network_type_t type) {
  for (const auto& x : sub_nets) {
    if (x.net_num >= 0 && x.net_num < stl::ssize(nets)) {
      if (at(nets, x.net_num).type == type) {
        return true;
      }
    }
  }
  return false;
}

std::string WWIVMessageArea::TextWithAddedLines(const Message& message,
                                                const MessageAreaOptions& options) const {
  static const char crlf[] = "\r\n";
  std::ostringstream ss;
  const auto has_ftn = has_network_type(sub_.nets, net_networks_, network_type_t::ftn);
  // Right now we'll only add the Fido Kludge and also PID if we're also
  // responsible for sending out the message to the network.  Note that we
  // still add these FTN kludges in all message types.
  const auto control_d_zero = fmt::sprintf("%c0", CD);
  auto to_name = message.header().to();
  if (!to_name.empty() && !iequals(to_name, "All") && has_ftn) {
    // The "To:" name of the post on an FTN sub; networkf exports it as the
    // FTN To: user.
    ss << control_d_zero << "FidoAddr: " << to_name << crlf;
  }
  auto title = message.header().title();
  if (!title.empty() && title.front() != '"' && !has_ftn && options.add_re_and_by_line) {
    // Don't add RE: line if we have a "^D0FidoAddr" line.
    ss << "RE: " << title << crlf;
  }
  if (!to_name.empty() && !has_ftn && options.add_re_and_by_line) {
    ss << "BY: " << to_name << crlf;
  }
  ss << message.text().string();
  return ss.str();
}

size_t WWIVMessageArea::network_post_length(const Message& message,
                                            const MessageAreaOptions& options) const {
  const auto& h = message.header();
  // TITLE<nul>FROM<crlf>DATE<crlf>TEXT, as create_packet_from_wwiv_message
  // writes it after the subtype.
  return h.title().size() + 1 + h.from().size() + 2 + daten_to_wwivnet_time(h.daten()).size() + 2 +
         TextWithAddedLines(message, options).size();
}

bool WWIVMessageArea::has_network_post_limit() const {
  return has_network_type(sub_.nets, net_networks_, network_type_t::wwivnet);
}

bool WWIVMessageArea::AddMessage(Message& message, const MessageAreaOptions& options) {
  // Check this first, so that nothing is changed for a post that's refused.
  if (options.send_post_to_network && has_network_post_limit()) {
    if (const auto length = network_post_length(message, options);
        length > kMaxNetworkPostLength) {
      LOG(ERROR) << "Post '" << message.header().title() << "' is " << length
                 << " bytes, too long to send on the network; the most is "
                 << kMaxNetworkPostLength;
      return false;
    }
  }

  messagerec m{STORAGE_TYPE, 0xffffff};

  const auto& header = message.header();
  auto p = header.data();
  p.msg = m;
  p.ownersys = header.from_system();
  p.owneruser = header.from_usernum();
  if (p.qscan == 0) {
    // new message.
    VLOG(3) << "AddMessage needs a qscan";
    p.qscan = next_qscan_value_and_increment_post(api_->root_directory());
    if (p.qscan == 0) {
      LOG(ERROR) << "Failed to get qscan value!";
      return false;
    }
  } else {
    VLOG(2) << "AddMessage called with existing qscan ptr: title: " << message.header().title()
            << "; qscan: " << header.last_read();
  }
  p.daten = header.daten();
  p.status = header.status();

  static const char crlf[] = "\r\n";
  // Fix up the text first.
  message.set_text(TextWithAddedLines(message, options));

  // if (a()->user()->restrict_validate()) {
  //  p.status |= status_unvalidated;
  //}
  // A new post from this BBS goes out on the sub's networks, or waits for the
  // sysop to validate it if the sub needs that.  A post that came in from a
  // network (send_post_to_network is false) keeps the status its caller gave
  // it: network2 decides whether it is held for validation.
  auto send_to_network = false;
  if (!sub_.nets.empty() && options.send_post_to_network) {
    const auto needs_validation =
        (sub_.anony & anony_val_net) && !options.skip_network_validation;
    if (needs_validation) {
      p.status |= status_pending_net;
    } else {
      // valscan only looks on subs that need validation, so a post marked
      // pending anywhere else would never be sent.
      p.status &= ~status_pending_net;
      send_to_network = true;
    }
  }
  // As the BBS does: the sysop is told only about the first post waiting for
  // network validation.  Look before this post is added, so it isn't counted.
  const auto notify_sysop =
      !sub_.nets.empty() && (p.status & status_pending_net) && !HasPendingNetworkPost();

  // Set the text to be in WWIV Message Base Format.
  // FROM<CRLF>DATE<CRLF>TEXT
  std::ostringstream ss;
  ss << header.from() << crlf;
  ss << daten_to_wwivnet_time(header.daten()) << crlf;
  ss << message.text().string();
  auto text = ss.str();

  // WWIV 4.x requires a control-Z to terminate the message, WWIV 5.x
  // does not, and removes it on read.
  if (text.back() != CZ) {
    text.push_back(CZ);
  }

  auto msg = savefile(text);
  if (!msg) {
    LOG(ERROR) << "Failed to save message text.";
    return false;
  }
  p.msg = msg.value();
  if (!add_post(p)) {
    return false;
  }
  DeleteExcess();

  // Only once the post is saved: a post that couldn't be saved here isn't
  // sent out, nor is the sysop told about it.
  if (notify_sysop) {
    UserManager um(wwiv_api_->config());
    SSM ssm(wwiv_api_->config(), um);
    ssm.send_local(1, StrCat("Unvalidated net posts on: ", sub_.name));
  }
  if (send_to_network) {
    LOG(INFO) << "** Sending the newly added message out on all of the networks.";
    const auto& net = sub_.nets.front();
    // Create a base packet from the 1st network entry; send_post_to_subscribers
    // sends it on every network the sub is carried on.
    auto packet = create_packet_from_wwiv_message(message, net.stype, {});
    send_post_to_subscribers(wwiv_api_->network(), net.net_num, net.stype, sub_, packet, {},
                             subscribers_send_to_t::all_subscribers);
  }
  return true;
}

bool WWIVMessageArea::DeleteMessage(int message_number) {
  const auto num_messages = number_of_messages();
  if (message_number < 1) {
    return false;
  }
  if (message_number > num_messages) {
    return false;
  }

  DataFile<postrec> sub(sub_filename_,
                        File::modeBinary | File::modeCreateFile | File::modeReadWrite);
  if (!sub) {
    // TODO: throw exception
    return false;
  }
  postrec post{};
  sub.Read(message_number, &post);
  if (post.msg.storage_type != 2) {
    // We only support type-2 on the WWIV API.
    return false;
  }

  // Remove text.  Ignore the return code, try to remove the header anyway.
  (void)remove_link(post.msg);

  // Remove post record.
  for (auto cur = message_number + 1; cur <= num_messages; cur++) {
    postrec tmp{};
    sub.Read(cur, &tmp);
    sub.Write(cur - 1, &tmp);
  }

  // Update header.
  postrec header{};
  sub.Read(0, &header);
  // decrement number of posts.
  // TODO(rushfan): Should we check these?
  --header.owneruser;
  header.owneruser = static_cast<uint16_t>(std::max(0, num_messages - 1));
  sub.Write(0, &header);

  return true;
}

bool WWIVMessageArea::ResyncMessage(int& message_number) {
  const auto m = ReadMessage(message_number);
  if (!m) {
    if (const auto num_messages = number_of_messages(); message_number > num_messages) {
      message_number = num_messages;
      return true;
    }
    return false;
  }

  if (!HasSubChanged()) {
    // Since we also use resynch to see if were past the last message...
    // return true;
  }

  // remember m is destructed after this message call.
  return ResyncMessageImpl(message_number, m.value());
}

bool WWIVMessageArea::HasSubChanged() const {
  const auto last_read_header = this->header_;
  DataFile<postrec> sub(sub_filename_, File::modeBinary | File::modeReadOnly);
  const auto h = ReadHeader(sub);
  const auto current_read_header = h->raw_header();

  return current_read_header.mod_count > last_read_header.mod_count;
}

bool WWIVMessageArea::ResyncMessage(int& message_number, Message& raw_message) {
  if (!HasSubChanged()) {
    // Since we also use resynch to see if were past the last message...
    // return true;
  }

  // Assume it has changed.
  return ResyncMessageImpl(message_number, raw_message);
}

static bool IsSamePost(const postrec& l, const postrec& r) {
  return l.qscan == r.qscan && l.anony == r.anony && l.daten == r.daten &&
         l.ownersys == r.ownersys && l.owneruser == r.owneruser &&
         l.msg.stored_as == r.msg.stored_as;
}

bool WWIVMessageArea::ResyncMessageImpl(int& message_number, const Message& message) {
  const auto& p = message.header().data();

  if (const auto num_messages = number_of_messages(); message_number > num_messages) {
    message_number = num_messages;
    return true;
  }

  auto pp1 = ReadMessageHeader(message_number);
  if (!pp1) {
    return true;
  }

  if (IsSamePost(pp1->header_, p)) {
    return true;
  }
  if (p.qscan < pp1->header_.qscan) {
    if (const auto num_msgs = number_of_messages(); message_number > num_msgs) {
      message_number = num_msgs + 1;
    }
    for (auto i = message_number - 1; i > 0; i--) {
      pp1 = ReadMessageHeader(i);
      if (!pp1) {
        continue;
      }
      if (p.qscan >= pp1->header_.qscan || IsSamePost(p, pp1->header_)) {
        message_number = i;
        return true;
      }
    }
    message_number = 0;
    return true;
  }

  // Search the full list
  const auto num_msgs = number_of_messages();
  for (auto i = message_number + 1; i <= num_msgs; i++) {
    pp1 = ReadMessageHeader(i);
    if (!pp1) {
      continue;
    }
    if (p.qscan <= pp1->header_.qscan || IsSamePost(p, pp1->header_)) {
      message_number = i;
      return true;
    }
  }
  message_number = num_msgs;
  return true;
}

Message WWIVMessageArea::CreateMessage() {
  return Message(api_);
}

bool WWIVMessageArea::Exists(daten_t d, const std::string& title, uint16_t from_system,
                             uint16_t from_user) {
  if (from_user == 0) {
    // User 0 is anyone without a user number, so two different posts can match. networkf
    // imports all FTN posts as user 0.
    return false;
  }
  DataFile<postrec> sub(sub_filename_);
  if (!sub) {
    return false;
  }
  std::vector<postrec> headers;
  if (!sub.ReadVector(headers)) {
    return false;
  }

  // Records after the last post are left from deleted ones.
  const auto num_messages = CountMessages(sub);
  for (auto i = 1; i <= num_messages && i < stl::size_int(headers); i++) {
    const auto& h = headers[i];
    if (h.status & status_delete) {
      continue;
    }
    // Since we don't have a global message id, use the combination of
    // date + title + from system + from user.
    if (h.daten == d && iequals(h.title, title) && h.ownersys == from_system &&
        h.owneruser == from_user) {
      return true;
    }
  }

  return false;
}

const MessageAreaLastRead& WWIVMessageArea::last_read() const noexcept { return last_read_; }

message_anonymous_t WWIVMessageArea::anonymous_type() const noexcept {
  switch (sub_.anony & 0x0f) {
  case anony_none:
    return message_anonymous_t::anonymous_none;
  case anony_enable_anony:
    return message_anonymous_t::anonymous_allowed;
  case anony_enable_dear_abby:
    return message_anonymous_t::anonymous_dear_abby;
  case anony_force_anony:
    return message_anonymous_t::anonymous_forced;
  case anony_real_name:
    return message_anonymous_t::anonymous_real_names_only;
  default:
    // WTF CHECK?
    return message_anonymous_t::anonymous_none;
  }
}

// Implementation Details

bool WWIVMessageArea::add_post(const postrec& post) {
  DataFile<postrec> sub(sub_filename_, File::modeBinary | File::modeReadWrite);
  if (!sub) {
    return false;
  }
  if (sub.number_of_records() == 0) {
    return false;
  }
  auto wwiv_header = ReadHeader(sub);
  if (!wwiv_header->initialized()) {
    // This is an invalid header.
    return false;
  }
  const uint32_t msgnum = wwiv_header->increment_active_message_count();

  // add the new post
  if (!sub.Write(msgnum, &post)) {
    return false;
  }
  // No reason other than make sure we're not const.
  ++nonce_;
  // Write the header now.
  return WriteHeader(sub, *wwiv_header);
}

} // namespace wwiv::sdk::msgapi
