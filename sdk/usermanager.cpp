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
#include "sdk/usermanager.h"

#include "core/datafile.h"
#include "core/file.h"
#include "core/log.h"
#include "core/os.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/names.h"
#include "sdk/phone_numbers.h"
#include "sdk/ssm.h"
#include "sdk/status.h"
#include "sdk/user.h"
#include "sdk/msgapi/email_wwiv.h"
#include "sdk/msgapi/message_api_wwiv.h"
#include <filesystem>
#include <atomic>
#include <memory>
#include <system_error>
#include <vector>

using namespace wwiv::core;
using namespace wwiv::strings;
using namespace wwiv::sdk::msgapi;

namespace wwiv::sdk {

/////////////////////////////////////////////////////////////////////////////
// class UserManager

UserManager::UserManager(const wwiv::sdk::Config& config)
  : config_(config),
    data_directory_(config.datadir()), 
    userrec_length_(config.userrec_length()), 
    max_number_users_(config.max_users()),
    allow_writes_(true){
  if (config.versioned_config_dat()) {
    CHECK_EQ(config.userrec_length(), sizeof(userrec))
      << "For WWIV 5.2 or later, we expect the userrec length to match what's written\r\n"
      << " in config.dat.\r\n"
      << "Please use a version of this tool compiled with your WWIV BBS.\r\n"
      << "If you see this message running against a WWIV 4.x instance, it is a bug.\r\n"
      << "config.config()->userreclen: " << config.userrec_length()
      << "; sizeof(userrec): " << sizeof(userrec) << "\r\n";
  }
}

UserManager::~UserManager() = default;

int  UserManager::num_user_records() const {
  File userList(FilePath(data_directory_, USER_LST));
  if (userList.Open(File::modeReadOnly | File::modeBinary)) {
    return static_cast<int>(userList.length() / userrec_length_) - 1;
  }
  return 0;
}

bool UserManager::readuser(User *u, int user_number) const {
  File file(FilePath(data_directory_, USER_LST));
  if (!file.Open(File::modeReadOnly | File::modeBinary)) {
    u->data.inact = User::userDeleted; 
    u->FixUp();
    u->user_number_ = user_number;
    return false;
  }
  const auto nSize = file.length();
  const auto num_user_records = nSize / userrec_length_ - 1;

  if (user_number > num_user_records) {
    u->data.inact = User::userDeleted;
    u->FixUp();
    u->user_number_ = user_number;
    return false;
  }
  const auto pos = userrec_length_ * user_number;
  file.Seek(pos, File::Whence::begin);
  file.Read(&u->data, userrec_length_);
  u->FixUp();
  u->user_number_ = user_number;
  return true;
}

std::optional<User> UserManager::readuser(int user_number, mask m) const {
  User u{};
  if (readuser(&u, user_number)) {
    if (m == mask::active && (u.deleted() || u.inactive())) {
      return std::nullopt;
    }
    if (m == mask::non_deleted && u.deleted()) {
      return std::nullopt;
    }
    if (m == mask::non_inactive && u.inactive()) {
      return std::nullopt;
    }
    return {u};
  }
  return std::nullopt;
}

bool UserManager::writeuser(const User *pUser, int user_number) {
  if (user_number < 1 || user_number > max_number_users_ || !user_writes_allowed()) {
    return true;
  }

  if (File file(FilePath(data_directory_, USER_LST));
      file.Open(File::modeReadWrite | File::modeBinary | File::modeCreateFile)) {
    const auto pos = static_cast<long>(userrec_length_) * static_cast<long>(user_number);
    file.Seek(pos, File::Whence::begin);
    file.Write(&pUser->data, userrec_length_);
    return true;
  }
  return false;
}

bool UserManager::writeuser(const User& user, int user_number) {
  return writeuser(&user, user_number);
}

bool UserManager::writeuser(const std::optional<User>& user, int user_number) {
  if (!user) {
    return false;
  }
  return writeuser(user.value(), user_number);
}

// Deletes a record from NAMES.LST (DeleteSmallRec)
static void DeleteSmallRecord(StatusMgr& sm, Names& names, const char *name) {
  int found_user = names.FindUser(name);
  if (found_user < 1) {
    LOG(ERROR) << "#*#*#*#*#*#*#*# '" << name << "' NOT ABLE TO BE DELETED";
    LOG(ERROR) << "#*#*#*#*#*#*#*# Run //RESETF to fix it.";
    return;
  }

  sm.Run([&](Status& s) {
    names.Remove(found_user);
    s.decrement_num_users();
    s.increment_filechanged(Status::file_change_names);
    names.Save();
  });
}

// Inserts a record into NAMES.LST
static void InsertSmallRecord(StatusMgr& sm, Names& names, int user_number, const char *name) {
  sm.Run([&](Status& s) {
    names.Add(name, user_number);
    names.Save();
    s.increment_num_users();
    s.increment_filechanged(Status::file_change_names);
  });
}

static bool delete_votes(const std::filesystem::path& datadir, User& user) {
  DataFile<votingrec> voteFile(FilePath(datadir, VOTING_DAT),
                               File::modeReadWrite | File::modeBinary);
  if (!voteFile) {
    return false;
  }
  std::vector<votingrec> votes;
  voteFile.ReadVector(votes);
  const auto num_vote_records = voteFile.number_of_records();
  for (auto cur_vote = 0; cur_vote < 20; cur_vote++) {
    if (user.votes(cur_vote)) {
      if (cur_vote <= num_vote_records) {
        auto &v = wwiv::stl::at(votes, cur_vote);
        v.responses[user.votes(cur_vote) - 1].numresponses--;
      }
      user.votes(cur_vote, 0);
    }
  }
  voteFile.Seek(0);
  return voteFile.WriteVector(votes);
}

static bool deluser(int user_number, const Config& config, UserManager& um, 
  StatusMgr& sm, Names& names, WWIVMessageApi& api) {
  User user;
  um.readuser(&user, user_number);

  if (user.deleted()) {
    return true;
  }
  SSM ssm(config, um);
  ssm.delete_local_to_user(user_number);
  DeleteSmallRecord(sm, names, user.GetName());
  user.set_inact(User::userDeleted);
  user.email_waiting(0);
  {
    auto email = api.OpenEmail();
    email->DeleteAllMailToOrFrom(user_number);
  }

  delete_votes(config.datadir(), user);
  um.writeuser(&user, user_number);

  // TODO(rushfan): It's unclear if this is really the right place
  // to do this.  We could go either wya on this, let the caller handle
  // the other things (like phone numbers), or 
  PhoneNumbers pn(config);
  if (!pn.IsInitialized()) {
    return false;
  }
  pn.erase(user_number, user.voice_phone());
  pn.erase(user_number, user.data_phone());
  return true;
}

bool UserManager::delete_user(int user_number) {
  StatusMgr sm(config_.datadir(), [](int) {});
  Names names(config_);
  MessageApiOptions options;
  WWIVMessageApi api(options, config_, {}, new NullLastReadImpl());

  deluser(user_number, config_, *this, sm, names, api);
  return true;
}

bool UserManager::restore_user(int user_number) {
  User user;
  this->readuser(&user, user_number);

  if (!user.deleted()) {
    // Not deleted. Nothing to do.
    return true;
  }

  StatusMgr sm(config_.datadir(), [](int) {});
  Names names(config_);
  InsertSmallRecord(sm, names, user_number, user.GetName());
  user.clear_inact(User::userDeleted);
  this->writeuser(&user, user_number);

  PhoneNumbers pn(config_);
  if (!pn.IsInitialized()) {
    return false;
  }
  pn.insert(user_number, user.voice_phone());
  pn.insert(user_number, user.data_phone());
  return true;
}


namespace {

// Removes a temporary file, ignoring errors.
void remove_quietly(const std::filesystem::path& path) {
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
}

// Makes the backup owner read/write only on POSIX, so other local users can
// not read the plain text passwords in it. Does nothing on Windows.
void restrict_backup_permissions([[maybe_unused]] const std::filesystem::path& backup) {
#if !defined(_WIN32) && !defined(__OS2__)
  std::error_code ec;
  std::filesystem::permissions(backup,
                               std::filesystem::perms::owner_read |
                                   std::filesystem::perms::owner_write,
                               std::filesystem::perm_options::replace, ec);
  if (ec) {
    LOG(WARNING) << "Unable to restrict permissions on " << backup << ": " << ec.message();
  }
#endif
}

} // namespace

namespace {
// Set by tests to exercise the path used when hard links are not supported.
std::atomic<bool> force_no_hard_links_for_test{false};
} // namespace

void set_user_lst_backup_force_no_hard_links_for_test(bool force) {
  force_no_hard_links_for_test = force;
}

bool backup_user_lst_before_password_hash(const std::filesystem::path& datadir) {
  namespace fs = std::filesystem;
  const auto user_lst = FilePath(datadir, USER_LST);
  const auto backup = FilePath(datadir, "user.lst.backup.pre-password-hash");
  std::error_code ec;
  if (fs::exists(backup, ec)) {
    return true;
  }
  if (ec) {
    LOG(ERROR) << "Unable to check for " << backup << ": " << ec.message();
    return false;
  }
  if (!fs::exists(user_lst, ec)) {
    if (ec) {
      LOG(ERROR) << "Unable to check for " << user_lst << ": " << ec.message();
      return false;
    }
    // Nothing to back up yet, for example on a new board.
    return true;
  }

  // Copy to a temporary name first, so a copy that fails part way (for
  // example, disk full) does not leave a partial file that later looks like
  // a finished backup. The name is unique to this process and this call, so
  // nodes running at the same time never write the same temporary file, and
  // a stale temporary file left by an earlier crash is never reused.
  static std::atomic<unsigned int> call_number{0};
  auto temp = backup;
  temp += StrCat(".tmp.", wwiv::os::get_pid(), ".", call_number.fetch_add(1));
  fs::copy_file(user_lst, temp, fs::copy_options::overwrite_existing, ec);
  if (ec) {
    LOG(ERROR) << "Unable to back up " << user_lst << " to " << backup << ": " << ec.message();
    remove_quietly(temp);
    return false;
  }
  restrict_backup_permissions(temp);

  // A hard link fails if the backup already exists, so unlike rename it can
  // never replace a backup that another node made. The backup appears only
  // once it is complete.
  if (force_no_hard_links_for_test) {
    ec = std::make_error_code(std::errc::operation_not_supported);
  } else {
    fs::create_hard_link(temp, backup, ec);
  }
  if (!ec) {
    remove_quietly(temp);
    LOG(INFO) << "Backed up " << user_lst << " to " << backup << " before hashing passwords.";
    return true;
  }

  if (fs::exists(backup, ec)) {
    // Another node made the backup while this one was copying.
    remove_quietly(temp);
    return true;
  }

  // Hard links may not be supported, for example on FAT. Rename the
  // completed temporary file to the backup name, so the backup never
  // appears as a partial file. There is a tiny window here: on POSIX,
  // rename replaces an existing destination, so if another node creates the
  // backup between the check above and this rename, its backup is replaced
  // by this identical copy of user.lst, taken before either node writes a
  // hash.
  fs::rename(temp, backup, ec);
  if (!ec) {
    LOG(INFO) << "Backed up " << user_lst << " to " << backup << " before hashing passwords.";
    return true;
  }
  const auto rename_error = ec.message();
  const auto backup_exists = fs::exists(backup, ec);
  remove_quietly(temp);
  if (backup_exists) {
    // Another node made the backup first.
    return true;
  }
  LOG(ERROR) << "Unable to back up " << user_lst << " to " << backup << ": " << rename_error;
  return false;
}

} // namespace wwiv
