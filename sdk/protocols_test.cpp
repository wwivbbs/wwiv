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
#include "core/textfile.h"

#include "sdk/filenames.h"
#include "sdk/protocols.h"
#include "sdk/vardec.h"

#include <vector>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;
using wwiv::core::test::FileHelper;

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

void expect_builtin(const Protocols& p, int num, protocol_driver_t d) {
  const auto* e = p.by_number(num);
  ASSERT_NE(nullptr, e) << num;
  EXPECT_EQ(d, e->internal) << num;
}

} // namespace

TEST(ProtocolsTest, Numbers) {
  EXPECT_EQ(1, Protocols::number_of(0));
  EXPECT_EQ(4, Protocols::number_of(3));
  // 5 is Batch.
  EXPECT_EQ(6, Protocols::number_of(4));
  EXPECT_EQ(Protocols::kFirstExternal, Protocols::number_of(Protocols::kNumFixed));
}

TEST(ProtocolsTest, NoFiles_JustTheBuiltins) {
  FileHelper helper;
  const Protocols p(helper.TempDir());
  EXPECT_TRUE(p.IsInitialized());
  ASSERT_EQ(5u, p.protocols().size());
  expect_builtin(p, 1, protocol_driver_t::ascii);
  expect_builtin(p, 2, protocol_driver_t::xmodem);
  expect_builtin(p, 3, protocol_driver_t::xmodem_crc);
  expect_builtin(p, 4, protocol_driver_t::ymodem);
  EXPECT_EQ(nullptr, p.by_number(Protocols::kBatch));
  expect_builtin(p, 6, protocol_driver_t::zmodem);
  EXPECT_EQ(nullptr, p.by_number(7));
  EXPECT_EQ(nullptr, p.by_number(0));
  EXPECT_EQ(6, p.max_number());
}

// The numbers users have saved keep meaning the same protocol.
TEST(ProtocolsTest, LoadsLegacyDat_SameNumbers) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT),
                                {legacy("Zmodem", "sz %3", 0), legacy("Kermit", "kermit %3", 7)});
  auto ymodem = legacy("Ymodem ext", "sb %3", 0);
  ymodem.othr = othr_override_internal;
  // Has commands but no override flag, so the BBS never used it.
  const auto ignored = legacy("Xmodem ext", "sx %3", 0);
  write_records<newexternalrec>(FilePath(dir, NINTERN_DAT), {ignored, {}, ymodem});

  const Protocols p(dir);
  ASSERT_EQ(7u, p.protocols().size());
  expect_builtin(p, 2, protocol_driver_t::xmodem);
  expect_builtin(p, 3, protocol_driver_t::xmodem_crc);
  // The override became Ymodem's slot running an external program.
  const auto* y = p.by_number(4);
  ASSERT_NE(nullptr, y);
  EXPECT_EQ(protocol_driver_t::ymodem, y->internal);
  EXPECT_TRUE(y->external);
  EXPECT_EQ(protocol_driver_t::none, active_driver(*y));
  EXPECT_EQ("Ymodem", y->description);
  EXPECT_EQ("sb %3", y->send_command);
  expect_builtin(p, 6, protocol_driver_t::zmodem);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("Zmodem", p.by_number(7)->description);
  EXPECT_EQ("sz %3", p.by_number(7)->send_command);
  ASSERT_NE(nullptr, p.by_number(8));
  EXPECT_EQ(7, p.by_number(8)->ok_exit_code);
  EXPECT_EQ(8, p.max_number());
}

TEST(ProtocolsTest, JsonRoundTrip_AndLegacyWritten) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  {
    Protocols p(dir);
    protocol_t fdsz{};
    fdsz.description = "FDSZ Zmodem";
    fdsz.send_command = "fdsz.sh %Z sz %3";
    fdsz.receive_command = "fdsz.sh %Z rz %3";
    fdsz.exec_mode = chain_exec_mode_t::sock_wwivfoss;
    p.protocols().push_back(fdsz);
    // An external program in Ymodem's place.
    auto& y = p.protocols().at(3);
    y.external = true;
    y.send_batch_command = "sb @%3";
    ASSERT_TRUE(p.Save());
  }
  ASSERT_TRUE(File::Exists(FilePath(dir, PROTOCOLS_JSON)));

  const Protocols p(dir);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("fdsz.sh %Z sz %3", p.by_number(7)->send_command);
  EXPECT_EQ(chain_exec_mode_t::sock_wwivfoss, p.by_number(7)->exec_mode);
  EXPECT_EQ(protocol_driver_t::ymodem, p.by_number(4)->internal);
  EXPECT_TRUE(p.by_number(4)->external);
  EXPECT_EQ("sb @%3", p.by_number(4)->send_batch_command);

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

// The legacy flags survive a trip through protocols.json and back to the
// .dat files.
TEST(ProtocolsTest, LegacyFlags_RoundTrip) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  auto ext = legacy("Bimodem", "bi %3", 0);
  ext.othr = othr_error_correct | othr_bimodem;
  auto ymodem = legacy("Ymodem ext", "sb %3", 0);
  ymodem.othr = othr_override_internal | othr_error_correct;
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT), {ext});
  write_records<newexternalrec>(FilePath(dir, NINTERN_DAT), {{}, {}, ymodem});
  {
    Protocols p(dir);
    ASSERT_NE(nullptr, p.by_number(7));
    EXPECT_TRUE(p.by_number(7)->error_correcting);
    EXPECT_TRUE(p.by_number(7)->bimodem);
    EXPECT_TRUE(p.by_number(4)->error_correcting);
    EXPECT_FALSE(p.by_number(4)->bimodem);
    ASSERT_TRUE(p.Save());
  }
  // Now from protocols.json.
  const Protocols p(dir);
  EXPECT_TRUE(p.by_number(7)->error_correcting);
  EXPECT_TRUE(p.by_number(7)->bimodem);
  const auto externs = read_records<newexternalrec>(FilePath(dir, NEXTERN_DAT));
  ASSERT_EQ(1u, externs.size());
  EXPECT_EQ(othr_error_correct | othr_bimodem, externs.at(0).othr);
  const auto interns = read_records<newexternalrec>(FilePath(dir, NINTERN_DAT));
  ASSERT_EQ(3u, interns.size());
  EXPECT_EQ(othr_override_internal | othr_error_correct, interns.at(2).othr);
}

TEST(ProtocolsTest, JsonPreferredOverDat) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  {
    Protocols p(dir);
    p.protocols().push_back({.description = "From JSON"});
    ASSERT_TRUE(p.Save());
  }
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT), {legacy("From DAT", "sz", 0)});
  const Protocols p(dir);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("From JSON", p.by_number(7)->description);
}

TEST(ProtocolsTest, NoExternalSlots_RemovesNintern) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  write_records<newexternalrec>(FilePath(dir, NINTERN_DAT), {{}, {}, {}});
  Protocols p(dir);
  ASSERT_TRUE(p.Save());
  EXPECT_FALSE(File::Exists(FilePath(dir, NINTERN_DAT)));
}

// A hand-edited protocols.json that lost a fixed slot gets it back, so the
// numbers after it don't shift.
TEST(ProtocolsTest, Json_MissingFixedSlot_Restored) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  {
    TextFile f(FilePath(dir, PROTOCOLS_JSON), "wt");
    f.Write(R"json({"version": 1, "protocols": [
      {"description": "ASCII", "internal": "ascii"},
      {"description": "Xmodem", "internal": "xmodem"},
      {"description": "Ymodem", "internal": "ymodem"},
      {"description": "Zmodem (Internal)", "internal": "zmodem"},
      {"description": "sexyz", "send_command": "sexyz %h sz %3"}]})json");
  }
  const Protocols p(dir);
  expect_builtin(p, 3, protocol_driver_t::xmodem_crc);
  expect_builtin(p, 4, protocol_driver_t::ymodem);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("sexyz", p.by_number(7)->description);
}

// Without Zmodem, the first external program must not slide into its
// place: users' saved protocol numbers would run a different program.
TEST(ProtocolsTest, Json_MissingZmodem_ExternalsKeepTheirNumbers) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  {
    TextFile f(FilePath(dir, PROTOCOLS_JSON), "wt");
    f.Write(R"json({"version": 1, "protocols": [
      {"description": "ASCII", "internal": "ascii"},
      {"description": "Xmodem", "internal": "xmodem"},
      {"description": "Xmodem-CRC", "internal": "xmodem_crc"},
      {"description": "Ymodem", "internal": "ymodem"},
      {"description": "sexyz", "send_command": "sexyz %h sz %3"},
      {"description": "fdsz", "send_command": "fdsz.sh %Z sz %3"}]})json");
  }
  const Protocols p(dir);
  expect_builtin(p, 6, protocol_driver_t::zmodem);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("sexyz", p.by_number(7)->description);
  ASSERT_NE(nullptr, p.by_number(8));
  EXPECT_EQ("fdsz", p.by_number(8)->description);
}

// A protocols.json that can't be read isn't replaced by the legacy files.
TEST(ProtocolsTest, Json_Unreadable_NotOverwritten) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  const auto json_path = FilePath(dir, PROTOCOLS_JSON);
  const std::string broken = R"json({"version": 1, "protocols": [ {"description": "x",, } ]})json";
  {
    TextFile f(json_path, "wt");
    f.Write(broken);
  }
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT), {legacy("From DAT", "sz %3", 0)});

  Protocols p(dir);
  EXPECT_FALSE(p.IsInitialized());
  // The legacy files keep the BBS going meanwhile.
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("From DAT", p.by_number(7)->description);
  EXPECT_FALSE(p.Save());
  EXPECT_EQ(broken, helper.ReadFile(json_path));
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
