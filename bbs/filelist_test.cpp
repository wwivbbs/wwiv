/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2007-2022, WWIV Software Services               */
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
#include "bbs/application.h"
#include "bbs/batch.h"
#include "bbs/bbs.h"
#include "bbs/bbs_helper.h"
#include "bbs/listplus.h"
#include "bbs/tag.h"
#include "bbs/xfer.h"
#include "bbs/xferovl.h"
#include "core/datetime.h"
#include "core/strings.h"
#include "sdk/files/dirs.h"
#include "sdk/files/files.h"

#include "gtest/gtest.h"
#include <string>

using namespace wwiv::core;
using namespace wwiv::strings;
using wwiv::sdk::files::directory_t;
using wwiv::sdk::files::FileRecord;

// What callers see for the files in an area.
class FileListTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    a()->init_status_and_instances_for_test();
    a()->init_file_areas_for_test();
    helper.user()->screen_width(80);
    helper.user()->screen_lines(25);

    directory_t d{};
    d.name = "Downloads";
    d.filename = "dloads";
    ASSERT_TRUE(helper.files().Mkdir("dl"));
    d.path = helper.files().DirName("dl");
    ASSERT_TRUE(a()->dirs().insert(0, d));
    ASSERT_TRUE(a()->fileapi()->Create(d));
    a()->udir.clear();
    a()->udir.push_back({"0", 0});
    helper.files().CreateTempFile("dl/one.zip", "hello");

    f.set_filename("ONE.ZIP");
    f.set_description("The first file");
    f.set_uploaded_by("RUSHFAN #1");
    f.set_numbytes(2048);
    f.set_ownerusr(1);
    f.set_date(DateTime::from_time_t(1700042400));
    f.set_actual_date(DateTime::from_time_t(1599991200));
    f.set_downloads(7);
    dliscan1(0);
    ASSERT_TRUE(a()->current_file_area()->AddFile(f, "Line one\r\nLine two\r\n"));
    ASSERT_TRUE(a()->current_file_area()->Save());
    dliscan1(0);
    helper.io()->Clear();
  }

  BbsHelper helper{};
  FileRecord f;
};

TEST_F(FileListTest, PrintFileInfo) {
  EXPECT_EQ(1, printfileinfo(f, a()->dirs()[0]));
  EXPECT_EQ("Filename:    one.zip\r\n"
            "Description: The first file\r\n"
            "File size:   2k\r\n"
            "Apprx. time: 00:00:00\r\n"
            "Uploaded on: 11/15/23\r\n"
            "File date:   09/13/20\r\n"
            "Uploaded by: RUSHFAN #1\r\n"
            "Times D/L'd: 7\r\n"
            "\r\n"
            "Extended Description: \r\n"
            "Line one\r\n"
            "Line two\r\n",
            helper.io()->captured());
}

TEST_F(FileListTest, PrintFileInfo_NotThere) {
  File::Remove(FilePath(a()->dirs()[0].path, f));
  EXPECT_EQ(-1, printfileinfo(f, a()->dirs()[0]));
}

TEST_F(FileListTest, PrintInfo_Relist_Remlist) {
  auto abort = false;
  printinfo(f, &abort);
  EXPECT_FALSE(abort);
  ASSERT_EQ(1u, a()->filelist.size());
  EXPECT_EQ(0, a()->filelist[0].directory);
  EXPECT_EQ("\r1  ONE     .ZIP    2k    7 The first file\r\n", helper.io()->captured());

  relist();
  const std::string line(78, '-');
  EXPECT_EQ(StrCat(line, "\r\n1  ONE     .ZIP    2k     7 The first file\r\n\r", line, "\r\n"),
            helper.io()->captured());

  remlist("two.zip");
  EXPECT_EQ(1u, a()->filelist.size());
  remlist("one.zip");
  EXPECT_TRUE(a()->filelist.empty());
}

TEST_F(FileListTest, ListPlus) {
  helper.user()->data.lp_options = cfl_fname | cfl_extension | cfl_dloads | cfl_kbytes |
                                   cfl_description | cfl_date_uploaded | cfl_upby;
  search_record sr{};
  EXPECT_EQ(3, printinfo_plus(f, 1, 1, 20, &sr));
  EXPECT_EQ(3, check_lines_needed(f));
  EXPECT_EQ(" \xFE   1 ONE     .ZIP   7   2k  The first file\r\n"
            "                              UL: 11/15/23  New: 09/13/20  \r\n"
            "                              Upby: Rushfan #1     \r\n",
            helper.io()->captured());

  helper.io()->push_local_keys(" ");
  show_fileinfo(f);
  const std::string line(78, '\xCD');
  EXPECT_TRUE(helper.io()->captured().starts_with(
      StrCat(line, "\r\n",
             "  Filename    : ONE     .ZIP\r\n"
             "  Uploaded on : 11/15/23 by RUSHFAN #1\r\n"
             "  Newest file : 09/13/20\r\n"
             "  Size        : 2k\r\n"
             "  Downloads   : 7\r\n"
             "  Description : The first file\r\n"
             "Line one\r\n"
             "Line two\r\n",
             line, "\r\n")));
}

TEST_F(FileListTest, CompareCriteria) {
  search_record sr{};
  sr.filemask = "????????.ZIP";
  EXPECT_TRUE(compare_criteria(&sr, f));
  sr.filemask = "????????.ARJ";
  EXPECT_FALSE(compare_criteria(&sr, f));

  sr.filemask = "????????.ZIP";
  sr.nscandate = 1700042400;
  EXPECT_TRUE(compare_criteria(&sr, f));
  sr.nscandate = 1700042401;
  EXPECT_FALSE(compare_criteria(&sr, f));

  sr.nscandate = 0;
  sr.search_extended = true;
  sr.search = "first";
  EXPECT_TRUE(compare_criteria(&sr, f));
  sr.search = "second";
  EXPECT_FALSE(compare_criteria(&sr, f));
}
