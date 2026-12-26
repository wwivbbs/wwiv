/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2016-2022, WWIV Software Services             */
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
#include "bbs/ssh.h"

#ifdef _WIN32
#define NOCRYPT                /* Disable include of wincrypt.h */
#include <winsock2.h>
#pragma comment(lib, "Ws2_32.lib")
#include "WS2tcpip.h"
#else

#include <arpa/inet.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>

#endif  // _WIN32

#include "core/log.h"
#include "core/net.h"
#include <chrono>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

using wwiv::common::RemoteInfo;
using wwiv::common::RemoteSocketIO;
using wwiv::common::RemoteIO;

namespace wwiv::bbs{

struct socket_error: public std::runtime_error {
  socket_error(const std::string& message): std::runtime_error(message) {}
};

std::string SSHSession::GetAndClearRemoteUserName() {
  std::string temp = remote_username_;
  remote_username_.clear();
  return temp;
}

std::string SSHSession::GetAndClearRemotePassword() {
  std::string temp = remote_password_;
  remote_password_.clear();
  return temp;
}

static bool socket_avail(SOCKET sock, std::chrono::milliseconds wait) {
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(sock, &fds);

  timeval tv;
  tv.tv_sec = static_cast<int>(wait.count() / 1000);
  tv.tv_usec = static_cast<int>(wait.count() % 1000) * 1000;

  int result = select(sock + 1, &fds, 0, 0, &tv);
  if (result == SOCKET_ERROR) {
    throw socket_error("Error on select for socket.");
  }
  return result == 1;
}

// Reads from remote socket using session, writes to socket
static void reader_thread(SSHSession& session, SOCKET socket) {
  constexpr size_t size = 16 * 1024;
  std::unique_ptr<char[]> data = std::make_unique<char[]>(size);
  try {
    while (true) {
      if (session.closed()) {
        break;
      }
      if (!session.has_pending_data() &&
          !socket_avail(session.socket_handle(), session.max_read_wait())) {
        continue;
      }
      memset(data.get(), 0, size);
      int num_read = session.PopData(data.get(), size);
      if (num_read == -1) {
        // error.
        break;
      }
      if (num_read == 0) {
        // Only packets with no data for us, or part of a packet.
        continue;
      }
      int num_sent = send(socket, data.get(), num_read, 0);
      VLOG(1) << "reader_thread: sent " << num_sent;
    }
  } catch (const socket_error& e) {
    VLOG(1) << e.what();
  }
  closesocket(socket);
}

// Reads from local socket socket, writes to remote socket using session.
static void writer_thread(SSHSession& session, SOCKET socket) {
  constexpr size_t size = 16 * 1024;
  std::unique_ptr<char[]> data = std::make_unique<char[]>(size);
  try {
    while (true) {
        if (session.closed()) {
          break;
        }
      if (!socket_avail(socket, std::chrono::seconds(1))) {
        continue;
      }
      memset(data.get(), 0, size);
      int num_read = recv(socket, data.get(), size, 0);
      if (num_read > 0) {
        int num_sent = session.PushData(data.get(), num_read);
        VLOG(1) << "writer_thread: pushed_data: " << num_sent;
      }
    }
  } catch (const socket_error& e) {
    VLOG(1) << e.what();
  }
  closesocket(socket);
}

IOSSH::IOSSH(SOCKET ssh_socket, Key& key) 
  : ssh_socket_(ssh_socket), session_(ssh_socket, key) {
  static bool initialized = RemoteSocketIO::Initialize();
  if (!ssh_initalize()) {
    VLOG(1) << "ERROR INITIALIZING SSH (ssh_initalize)";
    closesocket(ssh_socket_);
    ssh_socket_ = INVALID_SOCKET;
    return;
  }
  if (!session_.initialized()) {
    //LOG(ERROR) << "ERROR INITIALIZING SSH (SSHSession::initialized)";
    closesocket(ssh_socket_);
    ssh_socket_ = INVALID_SOCKET;
    return;
  }
  io_.reset(new RemoteSocketIO(plain_socket_, false, false));
  RemoteInfo& info = remote_info();
  info.username = session_.GetAndClearRemoteUserName();
  info.password = session_.GetAndClearRemotePassword();

  initialized_ = true;
}

IOSSH::~IOSSH() {
  if (ssh_receive_thread_.joinable()) {
    ssh_receive_thread_.join();
  }
  if (ssh_send_thread_.joinable()) {
    ssh_send_thread_.join();
  }

  // Release the remote before it happens automatically.
  io_.reset(nullptr);

  std::cerr << "~IOSSH";
}

bool IOSSH::ssh_initalize() {
  sockaddr_in a{};

  SOCKET listener = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (listener == INVALID_SOCKET) {
#ifdef _WIN32    
    int last_error = WSAGetLastError();
#else
    int last_error = errno;
#endif
    VLOG(1) << "WSAGetLastError: " << last_error;
    return false;
  }

  // IP, localhost, any port.
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = 0;

  int result = bind(listener, reinterpret_cast<struct sockaddr*>(&a), sizeof(a));
  if (result == SOCKET_ERROR) {
    closesocket(listener);
    return false;
  }

  result = listen(listener, 1);
  if (result == SOCKET_ERROR) {
    closesocket(listener);
    return false;
  }

  socklen_t addr_len = sizeof(a);
  result = getsockname(listener, reinterpret_cast<struct sockaddr*>(&a), &addr_len);
  if (result == SOCKET_ERROR) {
    closesocket(listener);
    return false;
  }

  SOCKET pipe_socket = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
  result = connect(pipe_socket, reinterpret_cast<struct sockaddr*>(&a), addr_len);
  if (result == SOCKET_ERROR) {
    closesocket(listener);
    return false;
  }

  plain_socket_ = accept(listener, reinterpret_cast<struct sockaddr*>(&a), &addr_len);
  if (plain_socket_ == INVALID_SOCKET) {
    closesocket(listener);
    closesocket(pipe_socket);
    return false;
  }

  // Since we'll only ever accept one connection, we can close
  // the listener socket.
  closesocket(listener);

  // assign and start the threads.
  ssh_receive_thread_ = std::thread(reader_thread, std::ref(session_), pipe_socket);
  ssh_send_thread_ = std::thread(writer_thread, std::ref(session_), pipe_socket);
  return true;
}

bool IOSSH::open() { 
  if (!initialized_) return false;  
  
  remote_info().address = wwiv::core::GetRemotePeerAddress(ssh_socket_).value_or("");
  return io_->open(); 
}

void IOSSH::close(bool temporary) { 
  if (!initialized_) return;
  if (!temporary) {
    session_.close();
  }
  io_->close(temporary);
}

unsigned char IOSSH::getW() { 
  if (!initialized_) return 0;
  return io_->getW();
}
bool IOSSH::disconnect() {
  if (!initialized_) return false;
  return io_->disconnect();
}
void IOSSH::purgeIn() { 
  if (!initialized_) return;
  io_->purgeIn();
}
unsigned int IOSSH::put(unsigned char ch) { 
  if (!initialized_) return 0;
  return io_->put(ch);
}
unsigned int IOSSH::read(char *buffer, unsigned int count) {
  if (!initialized_) return 0;
  return io_->read(buffer, count);
}
unsigned int IOSSH::write(const char *buffer, unsigned int count, bool bNoTranslation) {
  if (!initialized_) return 0;
  return io_->write(buffer, count, bNoTranslation);
}
bool IOSSH::connected() { 
  if (!initialized_) return false;
  return io_->connected(); 
}

bool IOSSH::incoming() {
  if (!initialized_) return false;
  return io_->incoming();
}

unsigned int IOSSH::GetHandle() const { 
  if (!initialized_) return false;
  return io_->GetHandle();
}

unsigned int IOSSH::GetDoorHandle() const {
  if (!initialized_) return false;
  return io_->GetDoorHandle();
}

void IOSSH::set_binary_mode(bool b) {
  RemoteIO::set_binary_mode(b);
  if (io_) {
    io_->set_binary_mode(b);
  }
}

} // namespace wwiv::bbs
