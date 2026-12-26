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
/**************************************************************************/
#include "bbs/xfer.h"

#include "bbs/bbs_helper.h"
#include "common/context.h"
#include "common/datetime.h"
#include "core/datetime.h"
#include "local_io/wconstants.h"
#include "sdk/user.h"

#include "gtest/gtest.h"

namespace {

constexpr daten_t kNow = 1800000000;
constexpr daten_t kLastLogon = kNow - 10 * SECONDS_PER_DAY;
constexpr daten_t kPriorScan = kNow - 3 * SECONDS_PER_DAY;

} // namespace

TEST(NscanDatenTest, LogonWithZeroNscanDatenDefaultsToStartOfLocalDay) {
  // Not last_daten, so plain logons never advance the cutoff.
  const auto midnight = nscandate_for_logon(0, kNow);
  EXPECT_NE(midnight, kLastLogon);
  // Midnight is at or before now, less than 24 hours earlier (25 across a DST change),
  // and is 00:00:00 local time.
  EXPECT_LE(midnight, kNow);
  EXPECT_LT(kNow - midnight, static_cast<daten_t>(25 * SECONDS_PER_HOUR));
  const auto tm = wwiv::core::DateTime::from_daten(midnight).to_tm();
  EXPECT_EQ(tm.tm_hour, 0);
  EXPECT_EQ(tm.tm_min, 0);
  EXPECT_EQ(tm.tm_sec, 0);
  // Any time later the same local day gives the same cutoff.
  EXPECT_EQ(nscandate_for_logon(0, midnight + 12 * SECONDS_PER_HOUR), midnight);
}

TEST(NscanDatenTest, LogonWithNonZeroNscanDatenPreservesIt) {
  EXPECT_EQ(nscandate_for_logon(kPriorScan, kNow), kPriorScan);
}

TEST(NscanDatenTest, LogoffAfterScanningWithNoRecordedTimePreservesExisting) {
  // A scan flag without a recorded scan time must not zero out the stored value.
  EXPECT_EQ(nscan_daten_for_logoff(kPriorScan, true, 0), kPriorScan);
  EXPECT_EQ(nscan_daten_for_logoff(0, true, 0), 0u);
}

TEST(NscanDatenTest, LogoffWithoutScanningLeavesZeroUnchanged) {
  EXPECT_EQ(nscan_daten_for_logoff(0, false, 0), 0u);
}

TEST(NscanDatenTest, LogoffWithoutScanningLeavesPriorValueUnchanged) {
  EXPECT_EQ(nscan_daten_for_logoff(kPriorScan, false, 0), kPriorScan);
}

TEST(NscanDatenTest, LogoffAfterScanningUsesRecordedScanTime) {
  const auto scan_time = kNow - 60;
  EXPECT_EQ(nscan_daten_for_logoff(kPriorScan, true, scan_time), scan_time);
  EXPECT_EQ(nscan_daten_for_logoff(0, true, scan_time), scan_time);
  EXPECT_NE(nscan_daten_for_logoff(kPriorScan, true, scan_time), kLastLogon);
}

TEST(NscanDatenSessionTest, RecordNewFileScanKeepsSessionCutoff) {
  BbsHelper helper;
  helper.SetUp();
  a()->sess().nscandate(kPriorScan);
  record_new_file_scan(kNow);
  EXPECT_TRUE(a()->sess().scanned_files());
  EXPECT_EQ(a()->sess().nscan_scanned_daten(), kNow);
  // The scan itself still lists files newer than the session cutoff.
  EXPECT_EQ(a()->sess().nscandate(), kPriorScan);
}

TEST(NscanDatenSessionTest, SessionResetClearsScanState) {
  BbsHelper helper;
  helper.SetUp();
  record_new_file_scan(kNow);
  a()->sess().reset();
  EXPECT_FALSE(a()->sess().scanned_files());
  EXPECT_EQ(a()->sess().nscan_scanned_daten(), 0u);
}
