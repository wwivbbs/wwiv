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
// Tests SSHSession with DeuceSSH's own client calling it over a local socket.
#include "bbs/ssh.h"
#include "bbs/ssh_deucessh.h"

#include "common/remote_socket_io.h"
#include "core/net.h"
#include "core/test/file_helper.h"
#include "gtest/gtest.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deucessh-algorithms.h>
#include <deucessh-auth.h>
#include <deucessh-conn.h>
#include <deucessh.h>
#include <functional>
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
using std::chrono::steady_clock;
using wwiv::bbs::DeuceSshSocket;
using wwiv::bbs::IOSSH;
using wwiv::bbs::Key;
using wwiv::bbs::SSHSession;

namespace {

constexpr char PASSPHRASE[] = "syspass";

// Generating a key is slow, so the tests share one. They have to: DeuceSSH
// doesn't take another key after the first session.
Key& host_key() {
  static wwiv::core::test::FileHelper files;
  static const auto key = [] {
    auto k = std::make_unique<Key>(files.Dir(Key::FILENAME).string(), PASSPHRASE);
    EXPECT_TRUE(k->Create());
    return k;
  }();
  return *key;
}

dssh_hostkey_decision accept_host_key(const char*, unsigned int, const uint8_t*, const uint8_t*,
                                      size_t, void*) {
  return DSSH_HOSTKEY_ACCEPT;
}

} // namespace

// These are first, since keys can't change after the first session.
TEST(SshDeucesshKeyTest, OpenNeedsThePassphrase) {
  wwiv::core::test::FileHelper files;
  const auto path = files.Dir(Key::FILENAME).string();
  EXPECT_FALSE(Key(path, PASSPHRASE).Open());
  ASSERT_TRUE(Key(path, PASSPHRASE).Create());
  EXPECT_TRUE(Key(path, PASSPHRASE).Open());
  EXPECT_FALSE(Key(path, "other").Open());
  EXPECT_FALSE(Key(path, "").Open());
}

TEST(SshDeucesshKeyTest, NoPassphrase) {
  wwiv::core::test::FileHelper files;
  const auto path = files.Dir(Key::FILENAME).string();
  ASSERT_TRUE(Key(path, "").Create());
  EXPECT_TRUE(Key(path, "").Open());
}

class SshDeucesshTest : public testing::Test {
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

    // The connection waits in the listener's queue until Answer.
    client_socket_ = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_EQ(0, connect(client_socket_, reinterpret_cast<sockaddr*>(&a), sizeof(a)));
    client_io_ = std::make_unique<DeuceSshSocket>(client_socket_);
    client_io_->set_deadline(steady_clock::now() + 60s);
    client_ = dssh_session_init(true, 0);
    ASSERT_NE(nullptr, client_);
    client_io_->Attach(client_);
    ASSERT_EQ(0, dssh_session_set_hostkey_verify_cb(client_, accept_host_key, nullptr));
  }

  void TearDown() override {
    HangUp();
    if (server_thread_.joinable()) {
      server_thread_.join();
    }
    session_.reset();
    closesocket(server_socket_);
    closesocket(listener_);
  }

  void HangUp() {
    dssh_session_cleanup(client_);
    client_ = nullptr;
    if (client_socket_ != INVALID_SOCKET) {
      closesocket(client_socket_);
      client_socket_ = INVALID_SOCKET;
    }
  }

  // Answers the call on another thread, since the constructors wait for the login.
  void Answer(const std::function<void(SOCKET)>& answer) {
    server_thread_ = std::thread([this, answer] { answer(accept(listener_, nullptr, nullptr)); });
  }

  void Connect() {
    Answer([this](SOCKET s) {
      server_socket_ = s;
      session_ = std::make_unique<SSHSession>(static_cast<int>(s), host_key());
    });
    ASSERT_EQ(0, dssh_transport_handshake(client_));
  }

  dssh_channel OpenShell() {
    dssh_chan_params params;
    dssh_chan_params_init(&params, DSSH_CHAN_SHELL);
    dssh_channel channel = nullptr;
    dssh_chan_open_ex(client_, &params, &channel);
    dssh_chan_params_free(&params);
    return channel;
  }

  void LoginAndOpenShell() {
    ASSERT_EQ(DSSH_AUTH_SUCCESS, dssh_auth_password(client_, "guest", "secret", nullptr, nullptr));
    ASSERT_EQ(0, dssh_session_start(client_));
    channel_ = OpenShell();
    ASSERT_NE(nullptr, channel_);
    server_thread_.join();
  }

  void Login() {
    Connect();
    LoginAndOpenShell();
    ASSERT_TRUE(session_->initialized());
  }

  // Reads what the client sent, the way ssh.cpp's reader_thread does.
  std::string ServerRead(size_t size) {
    std::string received;
    char buf[1000];
    const auto deadline = steady_clock::now() + 20s;
    while (received.size() < size && steady_clock::now() < deadline) {
      if (!session_->has_pending_data()) {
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

  void ClientWrite(const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
      ASSERT_NE(0, dssh_chan_poll(channel_, DSSH_POLL_WRITE, 20000));
      const auto n = dssh_chan_write(
          channel_, 0, reinterpret_cast<const uint8_t*>(data.data() + sent), data.size() - sent);
      ASSERT_GT(n, 0);
      sent += static_cast<size_t>(n);
    }
  }

  std::string ClientRead(size_t size) {
    std::string received;
    uint8_t buf[32 * 1024];
    while (received.size() < size && dssh_chan_poll(channel_, DSSH_POLL_READ, 20000) != 0) {
      const auto n = dssh_chan_read(channel_, 0, buf, sizeof(buf));
      if (n <= 0) {
        break;
      }
      received.append(reinterpret_cast<const char*>(buf), static_cast<size_t>(n));
    }
    return received;
  }

  SOCKET listener_{INVALID_SOCKET};
  SOCKET server_socket_{INVALID_SOCKET};
  SOCKET client_socket_{INVALID_SOCKET};
  std::thread server_thread_;
  std::unique_ptr<SSHSession> session_;
  std::unique_ptr<DeuceSshSocket> client_io_;
  dssh_session client_{nullptr};
  dssh_channel channel_{nullptr};
};

TEST_F(SshDeucesshTest, Password) {
  Login();
  EXPECT_EQ("guest", session_->GetAndClearRemoteUserName());
  EXPECT_EQ("secret", session_->GetAndClearRemotePassword());
}

// SyncTERM 1.9 sends a public key without asking what the server accepts, and
// asks for a password when that is refused (issue 1829).
TEST_F(SshDeucesshTest, PublicKeyFirst_ThenPassword) {
  Connect();
  ASSERT_EQ(0, dssh_session_generate_client_key(client_, "rsa-sha2-256", 2048));
  EXPECT_EQ(DSSH_AUTH_CONTINUE, dssh_auth_publickey(client_, "guest", "rsa-sha2-256", false));
  LoginAndOpenShell();
  EXPECT_EQ("guest", session_->GetAndClearRemoteUserName());
  EXPECT_EQ("secret", session_->GetAndClearRemotePassword());
}

TEST_F(SshDeucesshTest, SecondChannelRefused) {
  Login();
  std::thread reader([this] { EXPECT_EQ("x", ServerRead(1)); });
  EXPECT_EQ(nullptr, OpenShell());
  ClientWrite("x");
  reader.join();
}

// More than fits in the SSH window or the socket, both ways at once.
TEST_F(SshDeucesshTest, LargeTransfer) {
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
  std::thread client_writer([&] { ClientWrite(data); });
  const auto client_received = ClientRead(size);
  client_writer.join();
  writer.join();
  reader.join();
  EXPECT_EQ(static_cast<int>(size), pushed);
  // Not EXPECT_EQ, which would print all of it.
  EXPECT_TRUE(data == client_received);
  EXPECT_TRUE(data == server_received);
}

// DeuceSSH closes a channel that has too many events that nobody has read.
TEST_F(SshDeucesshTest, ManyWindowChanges) {
  Login();
  for (uint32_t i = 0; i < 200; i++) {
    ASSERT_EQ(0, dssh_chan_send_window_change(channel_, 80, 25 + i % 2, 0, 0));
  }
  ClientWrite("x");
  EXPECT_EQ("x", ServerRead(1));
}

TEST_F(SshDeucesshTest, ClientHangsUp) {
  Login();
  HangUp();
  EXPECT_EQ("", ServerRead(1));
  EXPECT_EQ(0, session_->PushData("hello", 5));
}

TEST_F(SshDeucesshTest, ServerHangsUp) {
  Login();
  EXPECT_EQ(5, session_->PushData("hello", 5));
  EXPECT_TRUE(session_->close());
  EXPECT_FALSE(session_->close());
  EXPECT_EQ("hello", ClientRead(100));
  char c;
  EXPECT_EQ(-1, session_->PopData(&c, 1));
}

// A caller who has stopped reading can't keep the BBS from hanging up.
TEST_F(SshDeucesshTest, ServerHangsUp_ClientNotReading) {
  Login();
  // The client stops, but its socket stays open.
  dssh_session_terminate(client_);
  const int small = 4096;
  for (const auto s : {server_socket_, client_socket_}) {
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&small), sizeof(small));
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&small), sizeof(small));
  }
  const std::string data(16 * 1024 * 1024, 'x');
  std::thread writer([&] {
    EXPECT_LT(session_->PushData(data.data(), data.size()), static_cast<int>(data.size()));
  });
  // As ssh.cpp's reader_thread does, for as long as the call lasts.
  std::thread reader([&] { ServerRead(1); });
  std::this_thread::sleep_for(500ms);
  const auto start = steady_clock::now();
  EXPECT_TRUE(session_->close());
  EXPECT_LT(steady_clock::now() - start, 15s);
  writer.join();
  reader.join();
}

TEST_F(SshDeucesshTest, LoginAbandoned) {
  Connect();
  HangUp();
  server_thread_.join();
  EXPECT_FALSE(session_->initialized());
}

// Such as a scanner looking for web servers.
TEST_F(SshDeucesshTest, Deadline_DataWaiting) {
  server_socket_ = accept(listener_, nullptr, nullptr);
  ASSERT_EQ(1, send(server_socket_, "x", 1, 0));
  client_io_->set_deadline(steady_clock::now());
  uint8_t ch;
  EXPECT_EQ(DSSH_ERROR_TIMEOUT, client_io_->Read(&ch, 1, client_));
}

TEST_F(SshDeucesshTest, NotSsh) {
  const std::string request = "GET / HTTP/1.1\r\n";
  ASSERT_EQ(static_cast<int>(request.size()),
            send(client_socket_, request.data(), static_cast<int>(request.size()), 0));
  const auto start = steady_clock::now();
  Answer([this](SOCKET s) {
    server_socket_ = s;
    session_ = std::make_unique<SSHSession>(static_cast<int>(s), host_key());
  });
  server_thread_.join();
  EXPECT_FALSE(session_->initialized());
  EXPECT_LT(steady_clock::now() - start, 10s);
}

// Every byte value goes through unchanged in both directions, as file transfers
// need. In text mode NULs are dropped, but 0xFF is data like any other.
TEST_F(SshDeucesshTest, IOSSH_BinaryMode) {
  std::string all;
  for (int i = 0; i < 256; i++) {
    // Twice, since telnet turns two 0xFF bytes into one.
    all.append(2, static_cast<char>(i));
  }

  std::unique_ptr<IOSSH> io;
  Answer([&io](SOCKET s) { io = std::make_unique<IOSSH>(s, host_key()); });
  ASSERT_EQ(0, dssh_transport_handshake(client_));
  LoginAndOpenShell();
  ASSERT_TRUE(io->open());

  io->set_binary_mode(true);
  EXPECT_EQ(all.size(), io->write(all.data(), static_cast<unsigned int>(all.size()), false));
  EXPECT_EQ(all, ClientRead(all.size()));

  ClientWrite(all);
  std::string received;
  const auto deadline = steady_clock::now() + 5s;
  while (received.size() < all.size() && steady_clock::now() < deadline) {
    char b[1000];
    received.append(b, io->read(b, sizeof(b)));
    std::this_thread::sleep_for(1ms);
  }
  EXPECT_EQ(all, received);
  io->close(false);
}
