/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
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
/**************************************************************************/
#include "sdk/msgapi/type2_pack.h"

#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/type2_text.h"
#include "sdk/sdk_helper.h"
#include "sdk/vardec.h"
#include "gtest/gtest.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::strings;

class Type2PackTest : public testing::Test {
protected:
  void SetUp() override { std::filesystem::create_directories(helper.msgsdir()); }

  [[nodiscard]] std::filesystem::path data_path(const std::string& fn) const {
    return FilePath(helper.datadir(), fn);
  }
  [[nodiscard]] std::filesystem::path text_path(const std::string& fn) const {
    return FilePath(helper.msgsdir(), fn);
  }

  messagerec SaveText(const std::string& fn, const std::string& text) {
    Type2Text t(text_path(fn));
    const auto m = t.savefile(text + "\x1a");
    EXPECT_TRUE(m);
    return m.value_or(messagerec{});
  }

  std::string ReadText(const std::string& fn, const messagerec& m) {
    Type2Text t(text_path(fn));
    return t.readfile(m).value_or("ERROR");
  }

  template <typename T> void WriteRecords(const std::string& fn, const std::vector<T>& records) {
    File f(data_path(fn));
    ASSERT_TRUE(
        f.Open(File::modeBinary | File::modeCreateFile | File::modeTruncate | File::modeReadWrite));
    f.Write(records.data(), records.size() * sizeof(T));
  }

  template <typename T> std::vector<T> ReadRecords(const std::string& fn) {
    DataFile<T> f(data_path(fn));
    std::vector<T> result;
    EXPECT_TRUE(f && f.ReadVector(result));
    return result;
  }

  static mailrec Mail(const std::string& title, const messagerec& msg) {
    mailrec m{};
    to_char_array(m.title, title);
    m.touser = 2;
    m.fromuser = 1;
    m.daten = 915192000;
    m.msg = msg;
    return m;
  }

  static mailrec DeletedMail() {
    mailrec m{};
    m.daten = 0xffffffff;
    m.msg.stored_as = 0xffffffff;
    return m;
  }

  // The number of files that start with prefix.
  static int CountFiles(const std::filesystem::path& dir, const std::string& prefix) {
    auto count = 0;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
      count += e.path().filename().string().starts_with(prefix) ? 1 : 0;
    }
    return count;
  }

  // Everything but where the text is.
  template <typename T> static bool SameExceptStoredAs(T a, T b) {
    a.msg.stored_as = b.msg.stored_as = 0;
    return memcmp(&a, &b, sizeof(T)) == 0;
  }

  SdkHelper helper;
};

TEST_F(Type2PackTest, Email) {
  const std::string long_text(3000, 'x');
  (void)SaveText("email.dat", "UNUSED 1" + std::string(5000, 'y'));
  const auto one = SaveText("email.dat", "One");
  (void)SaveText("email.dat", "UNUSED 2");
  const auto shared = SaveText("email.dat", long_text);
  const std::vector<mailrec> before{Mail("one", one), DeletedMail(), Mail("cc 1", shared),
                                    Mail("cc 2", shared)};
  WriteRecords("email.dat", before);

  const auto r = pack_email(helper.config(), true);
  ASSERT_TRUE(r) << r.error();
  EXPECT_EQ(3, r->num_messages);
  EXPECT_EQ(0, r->num_missing_text);
  EXPECT_LT(r->new_size, r->old_size);
  EXPECT_EQ(r->new_size, File(text_path("email.dat")).length());

  // Each mail is still in the same place.
  const auto after = ReadRecords<mailrec>("email.dat");
  ASSERT_EQ(before.size(), after.size());
  for (size_t i = 0; i < before.size(); i++) {
    EXPECT_TRUE(SameExceptStoredAs(before[i], after[i])) << i;
  }
  EXPECT_EQ("One", ReadText("email.dat", after[0].msg));
  EXPECT_EQ(long_text, ReadText("email.dat", after[2].msg));
  EXPECT_EQ(after[2].msg.stored_as, after[3].msg.stored_as);

  std::string raw(r->new_size, '\0');
  {
    File f(text_path("email.dat"));
    ASSERT_TRUE(f.Open(File::modeBinary | File::modeReadOnly));
    f.Read(raw.data(), raw.size());
  }
  EXPECT_FALSE(raw.contains("UNUSED"));

  // New mail doesn't overwrite any of it.
  EXPECT_EQ("New", ReadText("email.dat", SaveText("email.dat", "New")));
  EXPECT_EQ("One", ReadText("email.dat", after[0].msg));
  EXPECT_EQ(long_text, ReadText("email.dat", after[2].msg));

  // The backup is the mail from before.
  EXPECT_EQ(2, CountFiles(helper.datadir(), "email.dat"));
  EXPECT_EQ(2, CountFiles(helper.msgsdir(), "email.dat"));
}

TEST_F(Type2PackTest, Email_NoBackup) {
  WriteRecords<mailrec>("email.dat", {Mail("one", SaveText("email.dat", "One"))});
  ASSERT_TRUE(pack_email(helper.config(), false));
  EXPECT_EQ(1, CountFiles(helper.datadir(), "email.dat"));
  EXPECT_EQ(1, CountFiles(helper.msgsdir(), "email.dat"));
}

TEST_F(Type2PackTest, Email_NoneLeft) {
  (void)SaveText("email.dat", "UNUSED");
  WriteRecords<mailrec>("email.dat", {DeletedMail()});
  const auto r = pack_email(helper.config(), false);
  ASSERT_TRUE(r) << r.error();
  EXPECT_EQ(0, r->num_messages);
  EXPECT_EQ(GAT_SECTION_SIZE, r->new_size);
  EXPECT_EQ("New", ReadText("email.dat", SaveText("email.dat", "New")));
}

// A section of the text file holds about 1 MB, and a message can't be split between them.
TEST_F(Type2PackTest, Email_ManySections) {
  std::vector<std::string> texts;
  std::vector<mailrec> mail;
  for (const auto c : {'a', 'b', 'c'}) {
    texts.emplace_back(600000, c);
    mail.push_back(Mail("big", SaveText("email.dat", texts.back())));
  }
  texts.emplace_back("small");
  mail.push_back(Mail("small", SaveText("email.dat", texts.back())));
  WriteRecords("email.dat", mail);

  ASSERT_TRUE(pack_email(helper.config(), false));
  const auto after = ReadRecords<mailrec>("email.dat");
  ASSERT_EQ(texts.size(), after.size());
  for (size_t i = 0; i < texts.size(); i++) {
    EXPECT_TRUE(texts[i] == ReadText("email.dat", after[i].msg)) << i;
  }
}

TEST_F(Type2PackTest, Email_DamagedText) {
  const auto good = SaveText("email.dat", "Good");
  const auto loop = SaveText("email.dat", std::string(1000, 'x'));
  {
    // Point the last block of loop back at its first.
    Type2Text t(text_path("email.dat"));
    File f(text_path("email.dat"));
    ASSERT_TRUE(f.Open(File::modeBinary | File::modeReadWrite));
    auto gat = t.load_gat(f, 0);
    gat[loop.stored_as + 1] = static_cast<gati_t>(loop.stored_as);
    t.save_gat(f, 0, gat);
  }
  WriteRecords<mailrec>("email.dat",
                        {Mail("none", {2, 0xffffffff}), Mail("past the end", {2, 500 * 2048 + 5}),
                         Mail("loop", loop), Mail("good", good)});

  const auto r = pack_email(helper.config(), false);
  ASSERT_TRUE(r) << r.error();
  EXPECT_EQ(2, r->num_messages);
  EXPECT_EQ(2, r->num_missing_text);
  const auto after = ReadRecords<mailrec>("email.dat");
  ASSERT_EQ(4u, after.size());
  EXPECT_EQ("", ReadText("email.dat", after[0].msg));
  EXPECT_EQ("", ReadText("email.dat", after[1].msg));
  EXPECT_EQ(std::string(1000, 'x'), ReadText("email.dat", after[2].msg));
  EXPECT_EQ("Good", ReadText("email.dat", after[3].msg));
}

TEST_F(Type2PackTest, Email_CantCreate_ChangesNothing) {
  (void)SaveText("email.dat", "UNUSED");
  const auto one = SaveText("email.dat", "One");
  WriteRecords<mailrec>("email.dat", {Mail("one", one)});
  const auto size = File(text_path("email.dat")).length();
  std::filesystem::create_directories(FilePath(text_path("email.dat.new"), "x"));

  EXPECT_FALSE(pack_email(helper.config(), false));
  EXPECT_EQ(size, File(text_path("email.dat")).length());
  const auto after = ReadRecords<mailrec>("email.dat");
  ASSERT_EQ(1u, after.size());
  EXPECT_EQ(one.stored_as, after[0].msg.stored_as);
  EXPECT_FALSE(File::Exists(data_path("email.dat.new")));
}

// The last pack was killed after it replaced the text, and before it replaced the data file.
TEST_F(Type2PackTest, Email_LastPackDidNotFinish) {
  const auto old_text = text_path("email.dat.old");
  (void)SaveText("email.dat", "UNUSED");
  const auto one = SaveText("email.dat", "One");
  WriteRecords<mailrec>("email.dat", {Mail("one", one)});
  ASSERT_TRUE(File::Rename(text_path("email.dat"), old_text));
  (void)SaveText("email.dat", "One");
  WriteRecords<mailrec>("email.dat.new", {Mail("one", {2, 1})});

  // It keeps refusing, and says how to get the text back.
  for (auto i = 0; i < 2; i++) {
    const auto r = pack_email(helper.config(), false);
    ASSERT_FALSE(r);
    EXPECT_TRUE(r.error().contains(StrCat("Rename ", old_text.string()))) << r.error();
  }

  ASSERT_TRUE(File::Rename(old_text, text_path("email.dat")));
  const auto r = pack_email(helper.config(), false);
  ASSERT_TRUE(r) << r.error();
  const auto after = ReadRecords<mailrec>("email.dat");
  ASSERT_EQ(1u, after.size());
  EXPECT_EQ("One", ReadText("email.dat", after[0].msg));
}

// The last pack was killed after it replaced both files, so the old text isn't needed.
TEST_F(Type2PackTest, Email_LastPackLeftOldText) {
  const auto old_text = text_path("email.dat.old");
  const auto one = SaveText("email.dat", "One");
  WriteRecords<mailrec>("email.dat", {Mail("one", one)});
  ASSERT_TRUE(File::Copy(text_path("email.dat"), old_text));

  const auto r = pack_email(helper.config(), false);
  ASSERT_FALSE(r);
  EXPECT_TRUE(r.error().contains(StrCat("Delete ", old_text.string()))) << r.error();
  EXPECT_TRUE(File::Exists(old_text));
}

#ifndef _WIN32
TEST_F(Type2PackTest, Email_KeepsOwnerAndMode) {
  WriteRecords<mailrec>("email.dat", {Mail("one", SaveText("email.dat", "One"))});
  const auto data = data_path("email.dat");
  const auto text = text_path("email.dat");
  ASSERT_EQ(0, chmod(data.c_str(), 0660));
  ASSERT_EQ(0, chmod(text.c_str(), 0600));
  const auto is_root = geteuid() == 0;
  if (is_root) {
    ASSERT_EQ(0, chown(data.c_str(), 1234, 2345));
    ASSERT_EQ(0, chown(text.c_str(), 1234, 2345));
  }

  const auto r = pack_email(helper.config(), false);
  ASSERT_TRUE(r) << r.error();
  struct stat data_stat {};
  struct stat text_stat {};
  ASSERT_EQ(0, stat(data.c_str(), &data_stat));
  ASSERT_EQ(0, stat(text.c_str(), &text_stat));
  EXPECT_EQ(0660u, data_stat.st_mode & 07777);
  EXPECT_EQ(0600u, text_stat.st_mode & 07777);
  if (is_root) {
    for (const auto& s : {data_stat, text_stat}) {
      EXPECT_EQ(1234u, s.st_uid);
      EXPECT_EQ(2345u, s.st_gid);
    }
  }
}
#endif

#ifdef __linux__
// Reading the start of /proc/self/mem is an error, not the end of the file.
TEST_F(Type2PackTest, Email_ReadError_ChangesNothing) {
  const mailrec before = Mail("one", {2, 1});
  WriteRecords<mailrec>("email.dat", {before});
  std::filesystem::create_symlink("/proc/self/mem", text_path("email.dat"));

  const auto r = pack_email(helper.config(), false);
  ASSERT_FALSE(r);
  EXPECT_TRUE(r.error().starts_with("Unable to read")) << r.error();
  EXPECT_TRUE(std::filesystem::is_symlink(text_path("email.dat")));
  const auto after = ReadRecords<mailrec>("email.dat");
  ASSERT_EQ(1u, after.size());
  EXPECT_EQ(0, memcmp(&before, &after[0], sizeof(mailrec)));
  EXPECT_FALSE(File::Exists(data_path("email.dat.new")));
  EXPECT_FALSE(File::Exists(text_path("email.dat.new")));
}
#endif

TEST_F(Type2PackTest, Email_NoTextFile_Fails) {
  WriteRecords<mailrec>("email.dat", {Mail("one", {2, 1})});
  EXPECT_FALSE(pack_email(helper.config(), false));
  EXPECT_FALSE(File::Exists(text_path("email.dat")));
}

TEST_F(Type2PackTest, Sub) {
  std::vector<postrec> before(1);
  subfile_header_t header{};
  to_char_array(header.signature, "WWIV\x1A");
  header.active_message_count = 3;
  header.mod_count = 42;
  memcpy(before.data(), &header, sizeof(header));
  for (const auto* title : {"one", "two", "three"}) {
    (void)SaveText("general.dat", "UNUSED");
    postrec p{};
    to_char_array(p.title, title);
    p.qscan = static_cast<uint32_t>(100 + before.size());
    p.owneruser = 1;
    p.ownersys = 5;
    p.status = status_no_delete;
    p.msg = SaveText("general.dat", StrCat("Text of ", title));
    before.push_back(p);
  }
  // What's left of a deleted post, past the ones that are in use.
  before.push_back(before[3]);
  WriteRecords("general.sub", before);

  const auto r = pack_sub(helper.config(), "general", true);
  ASSERT_TRUE(r) << r.error();
  EXPECT_EQ(3, r->num_messages);
  EXPECT_LT(r->new_size, r->old_size);

  // Posts keep their qscan, so callers don't see them as new.
  const auto after = ReadRecords<postrec>("general.sub");
  ASSERT_EQ(before.size(), after.size());
  EXPECT_EQ(0, memcmp(&before[0], &after[0], sizeof(postrec)));
  for (size_t i = 1; i <= 3; i++) {
    EXPECT_TRUE(SameExceptStoredAs(before[i], after[i])) << i;
    EXPECT_EQ(StrCat("Text of ", before[i].title), ReadText("general.dat", after[i].msg));
  }
  EXPECT_EQ(2, CountFiles(helper.datadir(), "general.sub"));
  EXPECT_EQ(2, CountFiles(helper.msgsdir(), "general.dat"));
}
