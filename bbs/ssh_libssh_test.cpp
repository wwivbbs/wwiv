/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2026, WWIV Software Services                */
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
// Tests SSHSession with libssh's own client calling it over a local socket.
#include "bbs/ssh.h"

#include "common/remote_socket_io.h"
#include "core/net.h"
#include "core/test/file_helper.h"
#include "gtest/gtest.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <libssh/libssh.h>
#include <memory>
#include <string>
#include <thread>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif // _WIN32

using namespace std::chrono_literals;
using wwiv::bbs::IOSSH;
using wwiv::bbs::Key;
using wwiv::bbs::SSHSession;

namespace {

constexpr char PASSPHRASE[] = "syspass";

// Generating a key is slow, so the tests share one.
Key& host_key() {
  static wwiv::core::test::FileHelper files;
  static const auto key = [] {
    auto k = std::make_unique<Key>(files.Dir(Key::FILENAME).string(), PASSPHRASE);
    EXPECT_TRUE(k->Create());
    return k;
  }();
  return *key;
}

} // namespace

class SshLibsshTest : public testing::Test {
protected:
  void SetUp() override {
    wwiv::common::RemoteSocketIO::Initialize();
    host_key();

    listener_ = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ASSERT_EQ(0, bind(listener_, reinterpret_cast<sockaddr*>(&a), sizeof(a)));
    ASSERT_EQ(0, listen(listener_, 1));
    socklen_t len = sizeof(a);
    ASSERT_EQ(0, getsockname(listener_, reinterpret_cast<sockaddr*>(&a), &len));

    client_ = ssh_new();
    const int port = ntohs(a.sin_port);
    const long timeout = 20;
    const bool process_config = false;
    Option(SSH_OPTIONS_HOST, "127.0.0.1");
    Option(SSH_OPTIONS_PORT, &port);
    Option(SSH_OPTIONS_USER, "guest");
    Option(SSH_OPTIONS_TIMEOUT, &timeout);
    Option(SSH_OPTIONS_PROCESS_CONFIG, &process_config);
  }

  void TearDown() override {
    ssh_free(client_);
    if (server_thread_.joinable()) {
      server_thread_.join();
    }
    session_.reset();
    closesocket(server_socket_);
    closesocket(listener_);
  }

  void Option(ssh_options_e option, const void* value) {
    ASSERT_EQ(SSH_OK, ssh_options_set(client_, option, value)) << ssh_get_error(client_);
  }

  // Answers the call on another thread, since SSHSession's constructor waits
  // for the login.
  void Answer() {
    server_thread_ = std::thread([this] {
      server_socket_ = accept(listener_, nullptr, nullptr);
      session_ = std::make_unique<SSHSession>(static_cast<int>(server_socket_), host_key());
    });
  }

  void Connect() {
    Answer();
    ASSERT_EQ(SSH_OK, ssh_connect(client_)) << ssh_get_error(client_);
  }

  void OpenShell() {
    channel_ = ssh_channel_new(client_);
    ASSERT_EQ(SSH_OK, ssh_channel_open_session(channel_)) << ssh_get_error(client_);
    ASSERT_EQ(SSH_OK, ssh_channel_request_pty(channel_)) << ssh_get_error(client_);
    ASSERT_EQ(SSH_OK, ssh_channel_request_shell(channel_)) << ssh_get_error(client_);
    server_thread_.join();
    ASSERT_TRUE(session_->initialized());
  }

  void Login() {
    Connect();
    ASSERT_EQ(SSH_AUTH_SUCCESS, ssh_userauth_password(client_, nullptr, "secret"));
    OpenShell();
  }

  // Reads what the client sent, the way ssh.cpp's reader_thread does.
  std::string ServerRead(size_t size) {
    std::string received;
    char buf[1000];
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    while (received.size() < size && std::chrono::steady_clock::now() < deadline) {
      if (!session_->has_pending_data()) {
        std::this_thread::sleep_for(1ms);
        continue;
      }
      const int n = session_->PopData(buf, sizeof(buf));
      if (n < 0) {
        break;
      }
      received.append(buf, n);
    }
    return received;
  }

  SOCKET listener_{INVALID_SOCKET};
  SOCKET server_socket_{INVALID_SOCKET};
  std::thread server_thread_;
  std::unique_ptr<SSHSession> session_;
  ssh_session client_{nullptr};
  ssh_channel channel_{nullptr};
};

TEST_F(SshLibsshTest, Password) {
  Login();
  EXPECT_EQ("guest", session_->GetAndClearRemoteUserName());
  EXPECT_EQ("secret", session_->GetAndClearRemotePassword());
}

// SyncTERM 1.9 sends a public key without asking what the server accepts, and
// asks for a password when that is refused (issue 1829).
TEST_F(SshLibsshTest, PublicKeyFirst_ThenPassword) {
  Connect();
  ssh_key key = nullptr;
  ASSERT_EQ(SSH_OK, ssh_pki_generate_key(SSH_KEYTYPE_ED25519, nullptr, &key));
  EXPECT_EQ(SSH_AUTH_DENIED, ssh_userauth_publickey(client_, nullptr, key));
  ssh_key_free(key);
  EXPECT_EQ(SSH_AUTH_METHOD_PASSWORD, ssh_userauth_list(client_, nullptr));
  ASSERT_EQ(SSH_AUTH_SUCCESS, ssh_userauth_password(client_, nullptr, "secret"));
  OpenShell();
  EXPECT_EQ("guest", session_->GetAndClearRemoteUserName());
  EXPECT_EQ("secret", session_->GetAndClearRemotePassword());
}

TEST_F(SshLibsshTest, OldAlgorithms) {
  Option(SSH_OPTIONS_KEY_EXCHANGE, "diffie-hellman-group14-sha1");
  Option(SSH_OPTIONS_HOSTKEYS, "ssh-rsa");
  Option(SSH_OPTIONS_CIPHERS_C_S, "aes128-cbc");
  Option(SSH_OPTIONS_CIPHERS_S_C, "aes128-cbc");
  Option(SSH_OPTIONS_HMAC_C_S, "hmac-sha1");
  Option(SSH_OPTIONS_HMAC_S_C, "hmac-sha1");
  Login();
  EXPECT_EQ(5, session_->PushData("hello", 5));
}

TEST_F(SshLibsshTest, SecondChannelRefused) {
  Login();
  auto done = std::thread([this] { EXPECT_EQ("x", ServerRead(1)); });
  ssh_channel second = ssh_channel_new(client_);
  EXPECT_EQ(SSH_ERROR, ssh_channel_open_session(second));
  EXPECT_EQ(1, ssh_channel_write(channel_, "x", 1));
  done.join();
}

// More than fits in the SSH window or the socket, both ways at once.
TEST_F(SshLibsshTest, LargeTransfer) {
  Login();
  constexpr size_t size = 8 * 1024 * 1024;
  std::string data(size, '\0');
  for (size_t i = 0; i < size; i++) {
    data[i] = static_cast<char>((i * 31 + i / 251) & 0xff);
  }

  std::string server_received;
  int pushed = 0;
  std::thread reader([&] { server_received = ServerRead(size); });
  std::thread writer([&] { pushed = session_->PushData(data.data(), size); });

  ssh_set_blocking(client_, 0);
  std::string client_received;
  size_t sent = 0;
  std::string buf(32 * 1024, '\0');
  const auto deadline = std::chrono::steady_clock::now() + 40s;
  while ((client_received.size() < size || sent < size) &&
         std::chrono::steady_clock::now() < deadline) {
    if (sent < size) {
      const auto chunk = static_cast<uint32_t>(std::min(buf.size(), size - sent));
      const int n = ssh_channel_write(channel_, data.data() + sent, chunk);
      ASSERT_GE(n, 0) << ssh_get_error(client_);
      sent += n;
    }
    const int n =
        ssh_channel_read_nonblocking(channel_, buf.data(), static_cast<uint32_t>(buf.size()), 0);
    ASSERT_GE(n, 0) << ssh_get_error(client_);
    client_received.append(buf.data(), n);
  }
  ssh_blocking_flush(client_, 5000);
  writer.join();
  reader.join();
  EXPECT_EQ(static_cast<int>(size), pushed);
  // Not EXPECT_EQ, which would print all of it.
  EXPECT_TRUE(data == client_received);
  EXPECT_TRUE(data == server_received);
}

TEST_F(SshLibsshTest, ClientHangsUp) {
  Login();
  ssh_disconnect(client_);
  EXPECT_EQ("", ServerRead(1));
  EXPECT_EQ(0, session_->PushData("hello", 5));
}

TEST_F(SshLibsshTest, ServerHangsUp) {
  Login();
  EXPECT_TRUE(session_->close());
  EXPECT_FALSE(session_->close());
  char c;
  EXPECT_LE(ssh_channel_read(channel_, &c, 1, 0), 0);
  EXPECT_EQ(-1, session_->PopData(&c, 1));
}

TEST_F(SshLibsshTest, LoginAbandoned) {
  Connect();
  ssh_disconnect(client_);
  server_thread_.join();
  EXPECT_FALSE(session_->initialized());
}

// Every byte value goes through unchanged in both directions, as file transfers
// need. In text mode NULs are dropped, but 0xFF is data like any other.
TEST_F(SshLibsshTest, IOSSH_BinaryMode) {
  std::string all;
  for (int i = 0; i < 256; i++) {
    // Twice, since telnet turns two 0xFF bytes into one.
    all.append(2, static_cast<char>(i));
  }

  std::unique_ptr<IOSSH> io;
  server_thread_ = std::thread(
      [&] { io = std::make_unique<IOSSH>(accept(listener_, nullptr, nullptr), host_key()); });
  ASSERT_EQ(SSH_OK, ssh_connect(client_)) << ssh_get_error(client_);
  ASSERT_EQ(SSH_AUTH_SUCCESS, ssh_userauth_password(client_, nullptr, "secret"));
  channel_ = ssh_channel_new(client_);
  ASSERT_EQ(SSH_OK, ssh_channel_open_session(channel_)) << ssh_get_error(client_);
  ASSERT_EQ(SSH_OK, ssh_channel_request_shell(channel_)) << ssh_get_error(client_);
  server_thread_.join();
  ASSERT_TRUE(io->open());

  io->set_binary_mode(true);
  EXPECT_EQ(all.size(), io->write(all.data(), static_cast<unsigned int>(all.size()), false));
  std::string buf(all.size(), '\0');
  size_t got = 0;
  while (got < buf.size()) {
    const int n = ssh_channel_read_timeout(channel_, buf.data() + got,
                                           static_cast<uint32_t>(buf.size() - got), 0, 5000);
    if (n <= 0) {
      break;
    }
    got += n;
  }
  EXPECT_EQ(all, buf);

  EXPECT_EQ(static_cast<int>(all.size()),
            ssh_channel_write(channel_, all.data(), static_cast<uint32_t>(all.size())));
  std::string received;
  const auto deadline = std::chrono::steady_clock::now() + 5s;
  while (received.size() < all.size() && std::chrono::steady_clock::now() < deadline) {
    char b[1000];
    received.append(b, io->read(b, sizeof(b)));
    std::this_thread::sleep_for(1ms);
  }
  EXPECT_EQ(all, received);
  io->close(false);
}

TEST(SshLibsshKeyTest, OpenNeedsThePassphrase) {
  wwiv::core::test::FileHelper files;
  const auto path = files.Dir(Key::FILENAME).string();
  EXPECT_FALSE(Key(path, PASSPHRASE).Open());
  ASSERT_TRUE(Key(path, PASSPHRASE).Create());
  EXPECT_TRUE(Key(path, PASSPHRASE).Open());
  EXPECT_FALSE(Key(path, "other").Open());
  EXPECT_FALSE(Key(path, "").Open());
}

TEST(SshLibsshKeyTest, NoPassphrase) {
  wwiv::core::test::FileHelper files;
  const auto path = files.Dir(Key::FILENAME).string();
  ASSERT_TRUE(Key(path, "").Create());
  EXPECT_TRUE(Key(path, "").Open());
}
