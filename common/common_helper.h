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
#ifndef INCLUDED_COMMON_TEST_COMMON_HELPER_H
#define INCLUDED_COMMON_TEST_COMMON_HELPER_H

#include "common/context.h"
#include "common/remote_io.h"
#include "core/test/file_helper.h"
#include "local_io/local_io.h"
#include "sdk/chains.h"
#include "sdk/config.h"
#include "sdk/user.h"
#include <functional>
#include <memory>
#include <string>
#include <utility>

class TestIO;
class TestContext;


/*
 * 
 * Test helper for using code with heavy BBS dependencies.
 * 
 * To use, add an instance as a field in the test class.  Then invoke.
 * BbsHelper::SetUp before use. typically from Test::SetUp.
 */
class CommonHelper {
public:
  explicit CommonHelper(int instance_num);
  CommonHelper();
  virtual ~CommonHelper() = default;
  virtual void SetUp();
  [[nodiscard]] virtual wwiv::sdk::Config& config() const;
  [[nodiscard]] virtual wwiv::sdk::User* user() { return &common_user; }
  [[nodiscard]] TestIO* io() const { return io_.get(); }
  [[nodiscard]] virtual wwiv::common::SessionContext& sess();
  [[nodiscard]] virtual wwiv::common::Context& context();

  // Accessors for various directories
  wwiv::core::test::FileHelper& files() { return files_; }
  [[nodiscard]] const std::string& data() const { return dir_data_; }
  [[nodiscard]] const std::string& gfiles() const { return dir_gfiles_; }
  [[nodiscard]] const std::string& menus() const { return dir_menus_; }

  wwiv::core::test::FileHelper files_;
  std::string dir_data_;
  std::string dir_gfiles_;
  std::string dir_menus_;
  std::string current_menu_dir_;
  std::string dir_dloads_;
  std::string dir_msgs_;
  std::unique_ptr<TestIO> io_;

protected:
  std::unique_ptr<wwiv::sdk::Config> config_;

private:
  std::unique_ptr<wwiv::common::SessionContext> common_session_context_;
  wwiv::sdk::User common_user{};
  std::unique_ptr<TestContext> context_;
};


class TestIO {
public:
  TestIO();
  void Clear() { captured_.clear(); rcaptured_.clear(); }
  std::string captured();
  std::string rcaptured();
  /** Queues keys to be read from the local keyboard. */
  void push_local_keys(const std::string& keys);
  /** Runs fn once, just before the next local key is read: while the BBS waits for the user. */
  void before_next_local_key(std::function<void()> fn);
  /** Queues keys to be read from the remote caller. */
  void push_remote_keys(const std::string& keys);
  [[nodiscard]] wwiv::local::io::LocalIO* local_io() const { return local_io_; }
  [[nodiscard]] wwiv::common::RemoteIO* remote_io() const { return remote_io_; }
  /**
   * Hands ownership of the I/O objects to a caller that deletes them (bbs's Application).
   * local_io() and remote_io() keep returning them.
   */
  std::unique_ptr<wwiv::local::io::LocalIO> take_local_io() { return std::move(owned_local_io_); }
  std::unique_ptr<wwiv::common::RemoteIO> take_remote_io() { return std::move(owned_remote_io_); }

private:
  std::unique_ptr<wwiv::local::io::LocalIO> owned_local_io_;
  std::unique_ptr<wwiv::common::RemoteIO> owned_remote_io_;
  wwiv::local::io::LocalIO* local_io_;
  wwiv::common::RemoteIO* remote_io_;
  std::string captured_;
  std::string rcaptured_;
};

class TestLocalIO : public wwiv::local::io::LocalIO {
public:
  explicit TestLocalIO(std::string* captured);
  void Putch(unsigned char ch) override;
  void GotoXY(int, int) override {}
  [[nodiscard]] int WhereX() const noexcept override { return 0; }
  [[nodiscard]] int WhereY() const noexcept override { return 0; }
  void Lf() override {}
  void Cr() override {}
  void Cls() override {}
  void Backspace() override {}
  void PutchRaw(unsigned char) override {}
  void Puts(const std::string& ) override {}
  void PutsXY(int, int, const std::string&) override {}
  void PutsXYA(int, int, int, const std::string&) override {}
  void FastPuts(const std::string&) override {}
  void set_protect(int) override {}
  void savescreen() override {}
  void restorescreen() override {}
  bool KeyPressed() override { return !keys.empty(); }
  [[nodiscard]] unsigned char GetChar() override {
    if (const auto fn = std::exchange(before_next_key, nullptr)) {
      fn();
    }
    if (keys.empty()) {
      return static_cast<unsigned char>(getchar());
    }
    const auto ch = static_cast<unsigned char>(keys.front());
    keys.erase(0, 1);
    return ch;
  }
  void MakeLocalWindow(int, int, int, int) override {}
  void SetCursor(int) override {}
  void ClrEol() override {}
  void WriteScreenBuffer(const char *) override {}
  [[nodiscard]] int GetDefaultScreenBottom() const noexcept override { return 25; }
  void EditLine(char*, int, wwiv::local::io::AllowedKeys, wwiv::local::io::EditlineResult*,
                const char*) override {}
  void UpdateNativeTitleBar(const std::string&, int) override {}

  std::string* captured_;
  // Keys GetChar returns, in order.
  std::string keys;
  // Called once, by the next GetChar.
  std::function<void()> before_next_key;
};

class TestRemoteIO final : public wwiv::common::RemoteIO {
public:
  explicit TestRemoteIO(std::string* captured);
  ~TestRemoteIO() override = default;

  bool open() override { return true; }
  void close(bool) override {}
  unsigned char getW() override {
    if (keys.empty()) {
      return 0;
    }
    const auto ch = static_cast<unsigned char>(keys.front());
    keys.erase(0, 1);
    return ch;
  }
  bool disconnect() override { return true; }
  void purgeIn() override { keys.clear(); }
  unsigned int put(unsigned char ch) override;
  unsigned int write(const char *buffer, unsigned int count, bool bNoTranslation = false) override;
  unsigned int read(char *, unsigned int) override { return 0; }
  bool connected() override { return is_connected; }
  bool incoming() override { return !keys.empty(); }
  [[nodiscard]] unsigned int GetHandle() const override { return handle; }

  // Keys getW returns, in order, as if sent by the caller.
  std::string keys;
  // What GetHandle (and so GetDoorHandle) returns.
  unsigned int handle{0};
  // What connected returns; false is a caller who hung up.
  bool is_connected{true};

private:
  std::string* captured_;
};

class TestContext final : public wwiv::common::Context {
public:
  explicit TestContext(CommonHelper& helper);
  [[nodiscard]] wwiv::sdk::Config& config() override { return helper_.config(); }
  [[nodiscard]] wwiv::sdk::User& u() override { return *helper_.user(); }
  wwiv::common::SessionContext& session_context() override { return sess_ctx_; }
  [[nodiscard]] bool mci_enabled() const override { return true; }
  [[nodiscard]] const std::vector<editorrec>& editors() const { return editors_; }
  [[nodiscard]] const wwiv::sdk::Chains& chains() const { return chains_; }

  CommonHelper& helper_;
  wwiv::common::SessionContext sess_ctx_;
  std::vector<editorrec> editors_;
  wwiv::sdk::Chains chains_;
};

#endif
