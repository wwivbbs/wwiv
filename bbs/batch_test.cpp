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
#include "bbs/batch.h"

#include "bbs/application.h"
#include "bbs/bbs.h"
#include "bbs/bbs_helper.h"
#include "bbs/srsend.h"
#include "core/strings.h"
#include "sdk/files/dirs.h"
#include "sdk/files/files.h"

#include "gtest/gtest.h"
#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using wwiv::sdk::files::directory_t;
using wwiv::sdk::files::FileRecord;

// The built-in Zmodem batch download, with a fake Zmodem sender.
class ZmodemBatchDownloadTest : public ::testing::Test {
protected:
  void SetUp() override {
    helper.SetUp();
    a()->init_status_and_instances_for_test();
    a()->init_file_areas_for_test();
    a()->sess().incom(true);

    directory_t d{};
    d.name = "Downloads";
    d.filename = "dloads";
    ASSERT_TRUE(helper.files().Mkdir("dl"));
    d.path = helper.files().DirName("dl");
    ASSERT_TRUE(a()->dirs().insert(0, d));
    ASSERT_TRUE(a()->fileapi()->Create(d));
    for (const auto* name : {"ONE.ZIP", "TWO.ZIP", "THREE.ZIP"}) {
      AddFile(name);
    }
  }

  void AddFile(const std::string& name) {
    FileRecord f;
    ASSERT_TRUE(f.set_filename(name));
    ASSERT_TRUE(f.set_description("A file"));
    f.set_numbytes(100);
    auto area = a()->fileapi()->Open(a()->dirs()[0]);
    ASSERT_NE(nullptr, area);
    ASSERT_TRUE(area->AddFile(f));
    ASSERT_TRUE(area->Close());
    a()->batch().AddBatch(BatchEntry(f.filename(), 0, 100, true));
  }

  // Runs the batch.  The fake sender gives results[name] for a file, or sent.
  void Run(const std::map<std::string, zmodem_send_result_t>& results) {
    zmodem_batch_download(false, [&](const std::filesystem::path& p) {
      // The file is sent from disk, where its name may be lower case.
      const auto name = wwiv::strings::ToStringUpperCase(p.filename().string());
      attempted.push_back(name);
      const auto it = results.find(name);
      return it == results.end() ? zmodem_send_result_t::sent : it->second;
    });
  }

  std::vector<std::string> left() const {
    std::vector<std::string> r;
    for (const auto& e : a()->batch().entry) {
      r.push_back(e.aligned_filename());
    }
    return r;
  }

  BbsHelper helper{};
  std::vector<std::string> attempted;
};

TEST_F(ZmodemBatchDownloadTest, AllSent) {
  Run({});
  EXPECT_EQ(attempted, (std::vector<std::string>{"ONE.ZIP", "TWO.ZIP", "THREE.ZIP"}));
  EXPECT_TRUE(left().empty());
  EXPECT_EQ(3, a()->user()->downloaded());
}

TEST_F(ZmodemBatchDownloadTest, SkippedFile_BatchGoesOn) {
  Run({{"ONE.ZIP", zmodem_send_result_t::skipped}});
  EXPECT_EQ(attempted, (std::vector<std::string>{"ONE.ZIP", "TWO.ZIP", "THREE.ZIP"}));
  // The skipped file leaves the batch, but isn't counted as a download.
  EXPECT_TRUE(left().empty());
  EXPECT_EQ(2, a()->user()->downloaded());
}

TEST_F(ZmodemBatchDownloadTest, FailedFile_EndsBatch) {
  Run({{"TWO.ZIP", zmodem_send_result_t::failed}});
  EXPECT_EQ(attempted, (std::vector<std::string>{"ONE.ZIP", "TWO.ZIP"}));
  EXPECT_EQ(left(), (std::vector<std::string>{"TWO     .ZIP", "THREE   .ZIP"}));
  EXPECT_EQ(1, a()->user()->downloaded());
}

TEST(BatchEntryTest, Time) {
  // At 38400 bps a megabyte takes about 5 1/2 minutes, and a small file none.
  EXPECT_EQ(330, BatchEntry("BIG.ZIP", 0, 1'000'000, true).time(38400));
  EXPECT_EQ(0, BatchEntry("SMALL.ZIP", 0, 100, true).time(38400));
  EXPECT_EQ(0, BatchEntry("BIG.ZIP", 0, 1'000'000, true).time(0));
}

TEST(BatchEntryTest, TimeToTransfer) {
  EXPECT_EQ(std::chrono::seconds(330), time_to_transfer(1'000'000, 38400));
  EXPECT_EQ(std::chrono::seconds(0), time_to_transfer(100, 38400));
}
