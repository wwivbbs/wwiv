/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                Copyright (C)2026, WWIV Software Services               */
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
#include "bbs/email_fixture.h"

#include "bbs/bbs.h"
#include "bbs/message_file.h"
#include "common/common_events.h"
#include "common/workspace.h"
#include "core/datafile.h"
#include "core/eventbus.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/names.h"
#include "sdk/net/legacy_net.h"
#include "sdk/net/networks.h"
#include "sdk/net/packets.h"
#include "sdk/user.h"
#include "sdk/usermanager.h"

#include <filesystem>
#include <utility>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::strings;

template <typename T> static std::vector<T> ReadRecords(const std::filesystem::path& path) {
  std::vector<T> result;
  if (DataFile<T> file(path); file) {
    file.ReadVector(result);
  }
  return result;
}

template <typename T> static void AppendRecord(const std::filesystem::path& path, const T& record) {
  File file(path);
  ASSERT_TRUE(file.Open(File::modeBinary | File::modeCreateFile | File::modeReadWrite));
  file.Seek(0, File::Whence::end);
  ASSERT_EQ(static_cast<File::size_type>(sizeof(T)), file.Write(&record, sizeof(T)));
}

// The fixture of the test that's running, or nullptr.
static EmailFixture* current = nullptr;

void EmailFixture::SetUp() {
  helper.SetUp();
  ASSERT_TRUE(helper.files().Mkdir("msgs"));
  ASSERT_TRUE(helper.files().Mkdir("temp"));
  helper.sess().dirs().temp_directory(helper.files().DirName("temp"));
  // Set these first, because UserManager copies them.
  helper.config().max_users(10);
  helper.config().raw_config().userreclen = sizeof(userrec);
  a()->init_status_and_instances_for_test();
  a()->init_users_for_test();
  // This reads the networks too, so add ours after it.
  a()->init_message_areas_for_test();
  a()->users()->set_user_writes_allowed(true);
  for (const auto user_number : {1, 2, 3}) {
    User user;
    user.set_name(StrCat("USER", user_number));
    a()->users()->writeuser(&user, user_number);
    a()->names()->Add(user.name(), user_number);
  }
  a()->sess().user_num(1);
  a()->sess().effective_sl(10);
  auto sl = a()->config()->sl(10);
  sl.emails = 20;
  a()->config()->sl(10, sl);
  // Don't ask about attaching a file to new mail.
  a()->config()->validated_sl(20);
  a()->config()->max_waiting(20);

  // This BBS is @1, and can reach @2.
  const auto dir = helper.files().CreateTempFilePath("net/x").parent_path();
  std::filesystem::create_directories(dir);
  const std::filesystem::path dir_with_slash = StrCat(dir.string(), File::pathSeparatorChar);
  ASSERT_TRUE(a()->nets().insert(0, Network(network_type_t::wwivnet, "NetA", dir_with_slash, 1)));
  a()->set_net_num(0);
  net_system_list_rec system{};
  system.sysnum = 2;
  system.numhops = 1;
  AppendRecord(FilePath(dir, BBSDATA_NET), system);

  // The BBS updates this as mail is sent.
  AppendRecord(FilePath(a()->config()->datadir(), STATUS_DAT), statusrec_t{});
  ASSERT_TRUE(helper.files().Mkdir("attach"));
  a()->set_attach_dir_for_test(helper.files().DirName("attach"));

  // Handlers can't be removed, so add one that works for every test.
  [[maybe_unused]] static const auto registered = [] {
    bus().add_handler<wwiv::common::GiveupTimeslices>([] {
      if (current != nullptr) {
        current->TypeNextKey();
      }
    });
    return true;
  }();
  current = this;
}

void EmailFixture::TearDown() {
  current = nullptr;
  wwiv::common::use_workspace = false;
}

void EmailFixture::TypeNextKey() {
  if (keys_.empty()) {
    ADD_FAILURE() << "Waiting for a key, but there are none left.";
    a()->sess().hangup(true);
    // getkey needs something to return.
    helper.io()->push_local_keys("\r");
    return;
  }
  if (before_key_fn_ && keys_.front() == before_key_) {
    std::exchange(before_key_fn_, nullptr)();
  }
  helper.io()->push_local_keys(keys_.substr(0, 1));
  keys_.erase(0, 1);
}

std::string EmailFixture::Run(const std::string& keys, const std::function<void()>& fn) {
  keys_ = keys;
  (void)helper.io()->captured();
  fn();
  EXPECT_EQ("", keys_) << "Not all of the keys were used.";
  return helper.io()->captured();
}

void EmailFixture::BeforeKey(char key, std::function<void()> fn) {
  before_key_ = key;
  before_key_fn_ = std::move(fn);
}

void EmailFixture::MakeSysop() { a()->sess().effective_sl(255); }

mailrec EmailFixture::NewMail(const std::string& title, uint16_t to_user, uint16_t from_user,
                              uint16_t from_system) {
  mailrec m{};
  to_char_array(m.title, title);
  m.touser = to_user;
  m.fromuser = from_user;
  m.fromsys = from_system;
  if (from_system != 0) {
    m.status = status_new_net;
  }
  m.daten = static_cast<daten_t>(915192000 + mail().size());
  m.msg.storage_type = EMAIL_STORAGE;
  EXPECT_TRUE(savefile(StrCat("USER", from_user, " #", from_user,
                              "\r\nFri Jan 01 12:00:00 1999\r\nText of ", title, "\r\n\x1a"),
                       &m.msg, "email"));
  return m;
}

void EmailFixture::AddRecord(const mailrec& m) {
  AppendRecord(FilePath(a()->config()->datadir(), EMAIL_DAT), m);
  if (m.touser != 0 && m.tosys == 0) {
    auto user = ReadUser(m.touser);
    user.email_waiting(user.email_waiting() + 1);
    a()->users()->writeuser(&user, m.touser);
  }
}

mailrec EmailFixture::AddMail(const std::string& title, uint16_t user_number,
                              uint16_t system_number) {
  const auto m = NewMail(title, 1, user_number, system_number);
  AddRecord(m);
  return m;
}

void EmailFixture::AddAttachment(const mailrec& m, const std::string& filename) {
  filestatusrec fsr{};
  to_char_array(fsr.filename, filename);
  fsr.id = static_cast<int32_t>(m.daten);
  fsr.numbytes = 4;
  AppendRecord(FilePath(a()->config()->datadir(), ATTACH_DAT), fsr);
  TextFile file(FilePath(a()->GetAttachmentDirectory(), filename), "wt");
  ASSERT_TRUE(file.IsOpen());
  file.Write("data");
}

std::vector<mailrec> EmailFixture::mail() {
  return ReadRecords<mailrec>(FilePath(a()->config()->datadir(), EMAIL_DAT));
}

std::vector<std::string> EmailFixture::titles(int user_number) {
  std::vector<std::string> result;
  for (const auto& m : mail()) {
    if (m.tosys == 0 && m.touser == user_number) {
      result.emplace_back(m.title);
    }
  }
  return result;
}

std::string EmailFixture::text(const mailrec& m) {
  return readfile(&m.msg, "email").value_or("ERROR");
}

bool EmailFixture::text_file_is_empty() {
  messagerec next{};
  next.storage_type = EMAIL_STORAGE;
  EXPECT_TRUE(savefile("Next\r\n", &next, "email"));
  return next.stored_as == 1;
}

std::vector<std::string> EmailFixture::short_messages(int user_number) {
  std::vector<std::string> result;
  for (const auto& sm : ReadRecords<shortmsgrec>(FilePath(a()->config()->datadir(), SMW_DAT))) {
    if (sm.tosys == 0 && sm.touser == user_number) {
      result.emplace_back(sm.message);
    }
  }
  return result;
}

std::vector<std::pair<int, int>> EmailFixture::packets(const std::string& prefix) {
  std::vector<std::pair<int, int>> result;
  File f(FilePath(a()->nets()[0].dir, StrCat(prefix, a()->network_extension())));
  if (!f.Open(File::modeReadOnly | File::modeBinary)) {
    return result;
  }
  for (;;) {
    auto [packet, response] = read_packet(f, false);
    if (response != ReadNetPacketResponse::OK) {
      return result;
    }
    result.emplace_back(packet.nh.main_type, packet.nh.touser);
  }
}

std::vector<filestatusrec> EmailFixture::attachments() {
  return ReadRecords<filestatusrec>(FilePath(a()->config()->datadir(), ATTACH_DAT));
}

User EmailFixture::ReadUser(int user_number) {
  User user;
  EXPECT_TRUE(a()->users()->readuser(&user, user_number));
  return user;
}

void EmailFixture::SetEditorText(const std::string& text) {
  TextFile file(FilePath(a()->sess().dirs().temp_directory(), INPUT_MSG), "wt");
  file.WriteLine(text);
  wwiv::common::use_workspace = true;
}
