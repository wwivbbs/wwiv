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
#include "gtest/gtest.h"
#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "core/test/file_helper.h"

#include "sdk/filenames.h"
#include "sdk/protocols.h"
#include "sdk/vardec.h"

#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

namespace {

newexternalrec legacy(const std::string& desc, const std::string& send, uint16_t ok) {
  newexternalrec r{};
  to_char_array(r.description, desc);
  to_char_array(r.sendfn, send);
  to_char_array(r.receivefn, "rz %3");
  r.ok1 = ok;
  return r;
}

template <typename T>
void write_records(const std::filesystem::path& path, const std::vector<T>& v) {
  DataFile<T> f(path, File::modeBinary | File::modeReadWrite | File::modeCreateFile |
                          File::modeTruncate);
  ASSERT_TRUE(f);
  ASSERT_TRUE(f.WriteVector(v));
}

template <typename T> std::vector<T> read_records(const std::filesystem::path& path) {
  std::vector<T> v;
  if (DataFile<T> f(path); f) {
    f.ReadVector(v);
  }
  return v;
}

} // namespace

TEST(ProtocolsTest, NoFiles) {
  wwiv::core::test::FileHelper helper;
  const Protocols p(helper.TempDir());
  EXPECT_TRUE(p.IsInitialized());
  EXPECT_TRUE(p.external().empty());
  EXPECT_EQ(Protocols::kNumInternalOverrides, static_cast<int>(p.internal_overrides().size()));
}

TEST(ProtocolsTest, LoadsLegacyDat) {
  wwiv::core::test::FileHelper helper;
  const auto dir = helper.TempDir();
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT),
                                {legacy("Zmodem", "sz %3", 0), legacy("Kermit", "kermit %3", 7)});
  auto ymodem = legacy("Ymodem ext", "sb %3", 0);
  ymodem.othr = othr_override_internal;
  // Has commands but no override flag, so the BBS never used it.
  const auto ignored = legacy("Xmodem ext", "sx %3", 0);
  write_records<newexternalrec>(FilePath(dir, NINTERN_DAT), {ignored, {}, ymodem});

  const Protocols p(dir);
  ASSERT_EQ(2u, p.external().size());
  EXPECT_EQ("Zmodem", p.external().at(0).description);
  EXPECT_EQ("sz %3", p.external().at(0).send_command);
  EXPECT_EQ("rz %3", p.external().at(0).receive_command);
  EXPECT_EQ(7, p.external().at(1).ok_exit_code);
  EXPECT_EQ(chain_exec_mode_t::none, p.external().at(0).exec_mode);
  ASSERT_EQ(3u, p.internal_overrides().size());
  // Kept, but not used: it doesn't override the internal Xmodem.
  EXPECT_EQ("sx %3", p.internal_overrides().at(Protocols::kOverrideXmodem).send_command);
  EXPECT_FALSE(p.internal_overrides().at(Protocols::kOverrideXmodem).override_internal);
  EXPECT_EQ("sb %3", p.internal_overrides().at(Protocols::kOverrideYmodem).send_command);
  EXPECT_TRUE(p.internal_overrides().at(Protocols::kOverrideYmodem).override_internal);
}

TEST(ProtocolsTest, JsonRoundTrip_AndLegacyWritten) {
  wwiv::core::test::FileHelper helper;
  const auto dir = helper.TempDir();
  {
    Protocols p(dir);
    protocol_t fdsz{};
    fdsz.description = "FDSZ Zmodem";
    fdsz.send_command = "fdsz.sh %Z sz %3";
    fdsz.receive_command = "fdsz.sh %Z rz %3";
    fdsz.exec_mode = chain_exec_mode_t::sock_wwivfoss;
    p.external().push_back(fdsz);
    auto& ymodem = p.internal_overrides().at(Protocols::kOverrideYmodem);
    ymodem.send_batch_command = "sb @%3";
    ymodem.override_internal = true;
    ASSERT_TRUE(p.Save());
  }
  ASSERT_TRUE(File::Exists(FilePath(dir, PROTOCOLS_JSON)));

  const Protocols p(dir);
  ASSERT_EQ(1u, p.external().size());
  EXPECT_EQ("fdsz.sh %Z sz %3", p.external().at(0).send_command);
  EXPECT_EQ(chain_exec_mode_t::sock_wwivfoss, p.external().at(0).exec_mode);
  EXPECT_EQ("sb @%3",
            p.internal_overrides().at(Protocols::kOverrideYmodem).send_batch_command);

  // Older tools read the .dat files.
  const auto externs = read_records<newexternalrec>(FilePath(dir, NEXTERN_DAT));
  ASSERT_EQ(1u, externs.size());
  EXPECT_STREQ("FDSZ Zmodem", externs.at(0).description);
  EXPECT_STREQ("fdsz.sh %Z sz %3", externs.at(0).sendfn);
  const auto interns = read_records<newexternalrec>(FilePath(dir, NINTERN_DAT));
  ASSERT_EQ(3u, interns.size());
  EXPECT_FALSE(interns.at(0).othr & othr_override_internal);
  EXPECT_TRUE(interns.at(2).othr & othr_override_internal);
  EXPECT_STREQ("sb @%3", interns.at(2).sendbatchfn);
}

// Saving keeps what the .dat files held: nextern.dat's flags, and
// nintern.dat records that don't override anything.
TEST(ProtocolsTest, LegacyDat_SavedBackUnchanged) {
  wwiv::core::test::FileHelper helper;
  const auto dir = helper.TempDir();
  auto ext = legacy("Bimodem", "bi %3", 0);
  ext.othr = othr_error_correct | othr_bimodem;
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT), {ext});
  const auto unused = legacy("Xmodem ext", "sx %3", 0);
  write_records<newexternalrec>(FilePath(dir, NINTERN_DAT), {unused, {}, {}});
  {
    Protocols p(dir);
    ASSERT_TRUE(p.Save());
  }
  const auto externs = read_records<newexternalrec>(FilePath(dir, NEXTERN_DAT));
  ASSERT_EQ(1u, externs.size());
  EXPECT_EQ(othr_error_correct | othr_bimodem, externs.at(0).othr);
  const auto interns = read_records<newexternalrec>(FilePath(dir, NINTERN_DAT));
  ASSERT_EQ(3u, interns.size());
  EXPECT_STREQ("sx %3", interns.at(0).sendfn);
  EXPECT_EQ(0, interns.at(0).othr);
}

TEST(ProtocolsTest, JsonPreferredOverDat) {
  wwiv::core::test::FileHelper helper;
  const auto dir = helper.TempDir();
  {
    Protocols p(dir);
    p.external().push_back({.description = "From JSON"});
    ASSERT_TRUE(p.Save());
  }
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT), {legacy("From DAT", "sz", 0)});
  const Protocols p(dir);
  ASSERT_EQ(1u, p.external().size());
  EXPECT_EQ("From JSON", p.external().at(0).description);
}

TEST(ProtocolsTest, NoOverrides_RemovesNintern) {
  wwiv::core::test::FileHelper helper;
  const auto dir = helper.TempDir();
  write_records<newexternalrec>(FilePath(dir, NINTERN_DAT), {{}, {}, {}});
  Protocols p(dir);
  ASSERT_TRUE(p.Save());
  EXPECT_FALSE(File::Exists(FilePath(dir, NINTERN_DAT)));
}

TEST(ProtocolsTest, ExecFlags) {
  protocol_t p{};
  EXPECT_EQ(EFLAG_NOHUP, Protocols::exec_flags(p, EFLAG_NOHUP));

  p.exec_mode = chain_exec_mode_t::sock_wwivfoss;
  const auto f = Protocols::exec_flags(p, EFLAG_NOHUP);
  EXPECT_TRUE(f & EFLAG_LISTEN_SOCK);
  EXPECT_TRUE(f & EFLAG_WWIVFOSS);
  EXPECT_TRUE(f & EFLAG_BINARY);
  // Options that aren't about the connection carry over.
  EXPECT_TRUE(f & EFLAG_NOHUP);
  // The spawn option's own connection mode doesn't.
  EXPECT_FALSE(Protocols::exec_flags(p, EFLAG_STDIO | EFLAG_NOSCRIPT) & EFLAG_STDIO);
  EXPECT_TRUE(Protocols::exec_flags(p, EFLAG_STDIO | EFLAG_NOSCRIPT) & EFLAG_NOSCRIPT);

  p.exec_mode = chain_exec_mode_t::sock_port;
  EXPECT_TRUE(Protocols::exec_flags(p, 0) & EFLAG_LISTEN_SOCK);
  EXPECT_TRUE(Protocols::exec_flags(p, 0) & EFLAG_BINARY);
}
