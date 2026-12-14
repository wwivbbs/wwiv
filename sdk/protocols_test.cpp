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

void expect_builtin(const Protocols& p, int num, protocol_driver_t d) {
  const auto* e = p.by_number(num);
  ASSERT_NE(nullptr, e) << num;
  EXPECT_EQ(d, e->driver) << num;
}

void write_json(const std::filesystem::path& dir, const std::string& json) {
  TextFile f(FilePath(dir, PROTOCOLS_JSON), "wt");
  f.Write(json);
}

} // namespace

TEST(ProtocolsTest, NoFiles_JustTheBuiltins) {
  FileHelper helper;
  const Protocols p(helper.TempDir());
  EXPECT_TRUE(p.IsInitialized());
  ASSERT_EQ(4u, p.protocols().size());
  expect_builtin(p, 1, protocol_driver_t::ascii);
  // No built-in Xmodem.
  EXPECT_EQ(nullptr, p.by_number(2));
  expect_builtin(p, 3, protocol_driver_t::xmodem_crc);
  expect_builtin(p, 4, protocol_driver_t::ymodem);
  EXPECT_EQ(nullptr, p.by_number(Protocols::kBatch));
  expect_builtin(p, 6, protocol_driver_t::zmodem);
  EXPECT_EQ(nullptr, p.by_number(7));
  EXPECT_EQ(nullptr, p.by_number(0));
  EXPECT_EQ(6, p.max_number());
  EXPECT_EQ(Protocols::kFirstExternal, p.next_number());
}

TEST(ProtocolsTest, IsFixed) {
  EXPECT_TRUE(Protocols::is_fixed(1));
  EXPECT_FALSE(Protocols::is_fixed(2));
  EXPECT_TRUE(Protocols::is_fixed(3));
  EXPECT_TRUE(Protocols::is_fixed(4));
  EXPECT_FALSE(Protocols::is_fixed(Protocols::kBatch));
  EXPECT_TRUE(Protocols::is_fixed(6));
  EXPECT_FALSE(Protocols::is_fixed(7));
}

// The numbers users have saved keep meaning the same protocol.
TEST(ProtocolsTest, LoadsLegacyDat_SameNumbers) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT),
                                {legacy("Zmodem", "sz %3", 0), legacy("Kermit", "kermit %3", 7)});
  auto xmodem = legacy("Xmodem ext", "sx %3", 0);
  xmodem.othr = othr_override_internal;
  // Has commands but no override flag, so the BBS never used it.
  const auto ignored = legacy("Xmodem-CRC ext", "sx -c %3", 0);
  auto ymodem = legacy("Ymodem ext", "sb %3", 0);
  ymodem.othr = othr_override_internal;
  write_records<newexternalrec>(FilePath(dir, NINTERN_DAT), {xmodem, ignored, ymodem});

  const Protocols p(dir);
  ASSERT_EQ(7u, p.protocols().size());
  // The Xmodem override is now just a program, still number 2.
  const auto* x = p.by_number(2);
  ASSERT_NE(nullptr, x);
  EXPECT_EQ(protocol_driver_t::none, x->driver);
  EXPECT_EQ("Xmodem", x->description);
  EXPECT_EQ("sx %3", x->send_command);
  expect_builtin(p, 3, protocol_driver_t::xmodem_crc);
  // The override became Ymodem's place running an external program.
  const auto* y = p.by_number(4);
  ASSERT_NE(nullptr, y);
  EXPECT_EQ(protocol_driver_t::none, y->driver);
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

TEST(ProtocolsTest, JsonRoundTrip_NoLegacyFilesWritten) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  {
    Protocols p(dir);
    protocol_t fdsz{};
    fdsz.number = p.next_number();
    fdsz.description = "FDSZ Zmodem";
    fdsz.receive_command = "fdsz.sh %Z rz %3";
    fdsz.send_command = "fdsz.sh %Z sz %3";
    fdsz.exec_mode = chain_exec_mode_t::sock_wwivfoss;
    p.protocols().push_back(fdsz);
    // An external program in Ymodem's place.
    auto& y = p.protocols().at(2);
    ASSERT_EQ(4, y.number);
    y.driver = protocol_driver_t::none;
    y.send_batch_command = "sb @%3";
    ASSERT_TRUE(p.Save());
  }
  ASSERT_TRUE(File::Exists(FilePath(dir, PROTOCOLS_JSON)));
  EXPECT_FALSE(File::Exists(FilePath(dir, NEXTERN_DAT)));
  EXPECT_FALSE(File::Exists(FilePath(dir, NINTERN_DAT)));

  const Protocols p(dir);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("fdsz.sh %Z sz %3", p.by_number(7)->send_command);
  EXPECT_EQ(chain_exec_mode_t::sock_wwivfoss, p.by_number(7)->exec_mode);
  EXPECT_EQ(protocol_driver_t::none, p.by_number(4)->driver);
  EXPECT_EQ("sb @%3", p.by_number(4)->send_batch_command);
}

TEST(ProtocolsTest, JsonPreferredOverDat) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  {
    Protocols p(dir);
    protocol_t json{};
    json.number = 7;
    json.description = "From JSON";
    p.protocols().push_back(json);
    ASSERT_TRUE(p.Save());
  }
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT), {legacy("From DAT", "sz", 0)});
  const Protocols p(dir);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("From JSON", p.by_number(7)->description);
}

// Deleting a protocol leaves its number unused, and a new one never takes
// a number below the highest, so saved numbers don't change meaning.
TEST(ProtocolsTest, Json_NumbersKeptWithGaps) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  write_json(dir, R"json({"version": 2, "protocols": [
      {"number": 9, "description": "fdsz", "send_command": "fdsz.sh %Z sz %3"},
      {"number": 1, "description": "ASCII", "driver": "ascii"},
      {"number": 3, "description": "Xmodem-CRC", "driver": "xmodem_crc"},
      {"number": 4, "description": "Ymodem", "driver": "ymodem"},
      {"number": 6, "description": "Zmodem (Internal)", "driver": "zmodem"}]})json");
  const Protocols p(dir);
  EXPECT_EQ(nullptr, p.by_number(7));
  ASSERT_NE(nullptr, p.by_number(9));
  EXPECT_EQ("fdsz", p.by_number(9)->description);
  // Sorted by number.
  EXPECT_EQ(9, p.protocols().back().number);
  EXPECT_EQ(9, p.max_number());
  EXPECT_EQ(10, p.next_number());
}

// A hand-edited protocols.json that lost a fixed protocol gets it back.
TEST(ProtocolsTest, Json_MissingFixed_Restored) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  write_json(dir, R"json({"version": 2, "protocols": [
      {"number": 1, "description": "ASCII", "driver": "ascii"},
      {"number": 7, "description": "sexyz", "send_command": "sexyz %h sz %3"}]})json");
  const Protocols p(dir);
  expect_builtin(p, 3, protocol_driver_t::xmodem_crc);
  expect_builtin(p, 4, protocol_driver_t::ymodem);
  expect_builtin(p, 6, protocol_driver_t::zmodem);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("sexyz", p.by_number(7)->description);
}

TEST(ProtocolsTest, Json_BadEntries) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  write_json(dir, R"json({"version": 2, "protocols": [
      {"number": 7, "description": "first"},
      {"number": 7, "description": "duplicate"},
      {"number": 5, "description": "batch"},
      {"description": "no number"},
      {"number": 8, "description": "not zmodem", "driver": "zmodem"},
      {"number": 3, "description": "renamed", "driver": "ymodem"}]})json");
  const Protocols p(dir);
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("first", p.by_number(7)->description);
  EXPECT_EQ(nullptr, p.by_number(Protocols::kBatch));
  EXPECT_EQ(nullptr, p.by_number(0));
  // Only a fixed protocol can use a built-in driver, and only its own.
  ASSERT_NE(nullptr, p.by_number(8));
  EXPECT_EQ(protocol_driver_t::none, p.by_number(8)->driver);
  ASSERT_NE(nullptr, p.by_number(3));
  EXPECT_EQ(protocol_driver_t::none, p.by_number(3)->driver);
  // A fixed protocol keeps its own name.
  EXPECT_EQ("Xmodem-CRC", p.by_number(3)->description);
  // 1, 3, 4, 6, 7 and 8.
  EXPECT_EQ(6u, p.protocols().size());
}

// A protocols.json that can't be read isn't replaced by the legacy files.
TEST(ProtocolsTest, Json_Unreadable_NotOverwritten) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  const auto json_path = FilePath(dir, PROTOCOLS_JSON);
  const std::string broken = R"json({"version": 2, "protocols": [ {"description": "x",, } ]})json";
  write_json(dir, broken);
  write_records<newexternalrec>(FilePath(dir, NEXTERN_DAT), {legacy("From DAT", "sz %3", 0)});

  Protocols p(dir);
  EXPECT_FALSE(p.IsInitialized());
  // The legacy files keep the BBS going meanwhile.
  ASSERT_NE(nullptr, p.by_number(7));
  EXPECT_EQ("From DAT", p.by_number(7)->description);
  EXPECT_FALSE(p.Save());
  EXPECT_EQ(broken, helper.ReadFile(json_path));
}

// Version 1 numbered protocols by their place in the list; it's treated
// like an unreadable file rather than guessed at.
TEST(ProtocolsTest, Json_Version1_NotLoaded) {
  FileHelper helper;
  const auto dir = helper.TempDir();
  write_json(dir, R"json({"version": 1, "protocols": [
      {"description": "ASCII", "internal": "ascii"}]})json");
  Protocols p(dir);
  EXPECT_FALSE(p.IsInitialized());
  EXPECT_FALSE(p.Save());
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
