/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services              */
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
// Tests for archive-only upload directories and saved QWK archivers.
#include "bbs/application.h"
#include "bbs/bbs.h"
#include "bbs/bbs_helper.h"
#include "bbs/qwk/qwk_ui.h"
#include "bbs/qwk/qwk_mail_packet.h"
#include "core/strings.h"
#include "local_io/wconstants.h"
#include "sdk/files/dirs.h"
#include "sdk/files/file_record.h"
#include "sdk/files/files.h"
#include "sdk/vardec.h"

#include "gtest/gtest.h"
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

void normalupload(int dn);
int try_to_ul(const std::string& file_name);

namespace {
class ArchiveUploadTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    a()->init_status_and_instances_for_test();
    a()->init_file_areas_for_test();
    wwiv::sdk::files::directory_t d{};
    d.name = "Archives";
    d.filename = "archives";
    ASSERT_TRUE(helper.files().Mkdir("dl"));
    path_ = helper.files().DirName("dl");
    d.path = path_.string();
    d.mask = mask_archive;
    ASSERT_TRUE(a()->dirs().insert(0, d));
    ASSERT_TRUE(a()->fileapi()->Create(d));
    a()->arcs.assign(MAX_ARCS, arcrec{});
    set(0, "ZIP");
    set(4, "PAK");
    set(5, "ARC");
    set(6, "7Z");
    set(7, "TGZ");
    set(8, "LHA");
  }

  void set(size_t i, const std::string& ext) {
    wwiv::strings::to_char_array(a()->arcs[i].extension, ext);
  }

  std::string Upload(const std::string& name) {
    helper.io()->Clear();
    helper.io()->push_local_keys(name + "\rN");
    normalupload(0);
    return helper.io()->captured();
  }

  std::string TempUpload(const std::string& name) {
    helper.io()->Clear();
    // An existing destination stops an accepted upload after the archive check.
    const auto dest = path_ / wwiv::sdk::files::unalign(wwiv::sdk::files::align(name));
    {
      std::ofstream f(dest);
      f << "existing";
    }
    a()->user()->sl(10);
    a()->user()->dsl(10);
    a()->reset_effective_sl();
    helper.io()->push_local_keys("\r");
    try_to_ul(name);
    std::filesystem::remove(dest);
    return helper.io()->captured();
  }

  BbsHelper helper;
  std::filesystem::path path_;
};
} // namespace

TEST_F(ArchiveUploadTest, UploadAcceptsTwoAndThreeCharacterExtensions) {
  for (const auto* name : {"FOO.7Z", "FOO2.ZIP"}) {
    const auto out = Upload(name);
    EXPECT_EQ(std::string::npos, out.find("must be archived")) << name << "\n" << out;
    EXPECT_NE(std::string::npos, out.find("to Archives?")) << name << "\n" << out;
  }
}

TEST_F(ArchiveUploadTest, UploadStillRejectsUnknownExtension) {
  const auto out = Upload("FOO.TXT");
  EXPECT_NE(std::string::npos, out.find("must be archived")) << out;
}

TEST_F(ArchiveUploadTest, TempUploadAcceptsTwoAndThreeCharacterExtensions) {
  for (const auto* name : {"FOO.7Z", "FOO2.ZIP"}) {
    const auto out = TempUpload(name);
    EXPECT_EQ(std::string::npos, out.find("must be archived")) << name << "\n" << out;
    EXPECT_NE(std::string::npos, out.find("already here")) << name << "\n" << out;
  }
}

TEST_F(ArchiveUploadTest, TempUploadStillRejectsUnknownExtension) {
  const auto out = TempUpload("FOO.TXT");
  EXPECT_NE(std::string::npos, out.find("must be archived")) << out;
}

TEST_F(ArchiveUploadTest, QwkKeepsSavedArchivers) {
  const std::vector<std::pair<int, std::string>> choices = {
      {1, "ZIP"}, {5, "PAK"}, {6, "ARC"}, {7, "7Z"}};
  for (const auto& [value, ext] : choices) {
    a()->user()->data.qwk_archive = static_cast<uint16_t>(value);
    EXPECT_EQ(ext, wwiv::bbs::qwk::qwk_which_zip());
    EXPECT_EQ(value, a()->user()->data.qwk_archive);
  }
  set(6, "");
  a()->user()->data.qwk_archive = 7;
  EXPECT_EQ("ASK", wwiv::bbs::qwk::qwk_which_zip());
  EXPECT_EQ(0, a()->user()->data.qwk_archive);
}

TEST_F(ArchiveUploadTest, QwkSavedDefaultOnlyOffersFirstSevenArchivers) {
  bool abort = false;
  helper.io()->Clear();
  helper.io()->push_local_keys("7");
  EXPECT_EQ(7, wwiv::bbs::qwk::select_qwk_archiver(abort, true));
  EXPECT_FALSE(abort);
  const auto out = helper.io()->captured();
  EXPECT_NE(std::string::npos, out.find("7Z")) << out;
  EXPECT_EQ(std::string::npos, out.find("TGZ")) << out;

  helper.io()->Clear();
  helper.io()->push_local_keys("8");
  EXPECT_EQ(8, wwiv::bbs::qwk::select_qwk_archiver(abort, false));
  EXPECT_FALSE(abort);
  const auto once = helper.io()->captured();
  EXPECT_NE(std::string::npos, once.find("TGZ")) << once;
}

TEST_F(ArchiveUploadTest, QwkSavedArchiverBeyondLoadedArchiversAsks) {
  a()->arcs.resize(6);
  a()->user()->data.qwk_archive = 6;
  EXPECT_EQ("ARC", wwiv::bbs::qwk::qwk_which_zip());
  EXPECT_EQ(6, a()->user()->data.qwk_archive);

  a()->arcs.resize(4);
  a()->user()->data.qwk_archive = 7;
  EXPECT_EQ("ASK", wwiv::bbs::qwk::qwk_which_zip());
  EXPECT_EQ(0, a()->user()->data.qwk_archive);

  a()->arcs.clear();
  a()->user()->data.qwk_archive = 1;
  EXPECT_EQ("ASK", wwiv::bbs::qwk::qwk_which_zip());
  EXPECT_EQ(0, a()->user()->data.qwk_archive);
}

TEST_F(ArchiveUploadTest, QwkPacketWithMissingSavedArchiverPrompts) {
  a()->arcs.resize(4);
  a()->user()->data.qwk_archive = 7;
  a()->user()->data.qwk_dontscanfiles = 1;
  a()->user()->data.qwk_leave_bulletin = 1;
  helper.io()->Clear();
  helper.io()->push_local_keys("Q");
  wwiv::bbs::qwk::qwk_state state{};
  wwiv::bbs::qwk::finish_qwk(&state);
  const auto out = helper.io()->captured();
  EXPECT_NE(std::string::npos, out.find("Select an archiver")) << out;
}

TEST_F(ArchiveUploadTest, QwkOneTimeChoiceSupportsArchiversAboveNine) {
  for (size_t i = 9; i < MAX_ARCS; ++i) {
    set(i, "X" + std::to_string(i - 9));
  }
  set(0, "");
  bool abort = false;
  for (int num = 10; num <= 15; ++num) {
    const char key = static_cast<char>('A' + num - 10);
    helper.io()->Clear();
    helper.io()->push_local_keys(std::string(1, key) + "Q");
    EXPECT_EQ(num, wwiv::bbs::qwk::select_qwk_archiver(abort, false)) << num;
    EXPECT_FALSE(abort);
    if (!abort) {
      // Consume the fallback quit key, which is only used if the selection key is rejected.
      bool quit = false;
      EXPECT_EQ(0, wwiv::bbs::qwk::select_qwk_archiver(quit, false));
      EXPECT_TRUE(quit);
    }
    const auto out = helper.io()->captured();
    const auto x = "X" + std::to_string(num - 10);
    EXPECT_NE(std::string::npos, out.find(std::string(1, key) + ") " + x)) << out;
    EXPECT_EQ(std::string::npos, out.find(std::to_string(num) + ") " + x)) << out;
  }

  // The digits of a two-digit number must not select an unconfigured archiver.
  helper.io()->Clear();
  helper.io()->push_local_keys("10Q");
  EXPECT_EQ(0, wwiv::bbs::qwk::select_qwk_archiver(abort, false));
  EXPECT_TRUE(abort);

  abort = false;
  helper.io()->Clear();
  helper.io()->push_local_keys("7");
  EXPECT_EQ(7, wwiv::bbs::qwk::select_qwk_archiver(abort, false));
  helper.io()->Clear();
  helper.io()->push_local_keys("A7");
  EXPECT_EQ(7, wwiv::bbs::qwk::select_qwk_archiver(abort, true));
  const auto saved = helper.io()->captured();
  EXPECT_EQ(std::string::npos, saved.find("X0")) << saved;
}
