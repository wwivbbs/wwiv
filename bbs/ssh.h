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
/**************************************************************************/
#ifndef __INCLUDED_BBS_SSH_H__
#define __INCLUDED_BBS_SSH_H__

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "common/remote_io.h"
#include "common/remote_socket_io.h"

namespace wwiv {
namespace bbs {

// Key and SSHSession are the only parts that need an SSH library. They are
// implemented by ssh_cryptlib.cpp, ssh_libssh.cpp or ssh_deucessh.cpp; WWIV_SSH
// in CMake picks one.

// The BBS's SSH host key.
class Key {
public:
  // Name of the key file in the data directory. cryptlib has its own, since the
  // other libraries can't read it, nor can it read theirs.
  static const char* const FILENAME;

  Key(const std::string& filename, const std::string& password);
  ~Key();
  bool Open();
  bool Create();

  struct Impl;
  const Impl& impl() const { return *impl_; }

private:
  const std::string filename_;
  const std::string password_;
  std::unique_ptr<Impl> impl_;
};

// One caller's SSH connection. The constructor does the handshake and waits
// for a user name and password, which the BBS checks later.
class SSHSession {
public:
  struct Impl;

  SSHSession(int socket_handle, const Key& key);
  ~SSHSession();
  // Sends data to the caller. Returns the number of bytes sent.
  int PushData(const char* data, size_t size);
  // Reads what the caller has sent, without waiting for more. Returns the
  // number of bytes, 0 if there are none yet, or -1 if the connection ended.
  int PopData(char* data, size_t buffer_size);
  // True if PopData should be called even if the socket isn't readable.
  bool has_pending_data();
  // How long to wait on the socket before checking has_pending_data again.
  std::chrono::milliseconds max_read_wait() const;
  int socket_handle() const { return socket_handle_; }
  bool initialized() const { return initialized_; }
  bool closed() const { return closed_.load(); }
  bool close();
  std::string GetAndClearRemoteUserName();
  std::string GetAndClearRemotePassword();

private:
  std::unique_ptr<Impl> impl_;
  mutable std::mutex mu_;
  int socket_handle_{-1};
  bool initialized_{false};
  std::atomic<bool> closed_{false};
  std::string remote_username_;
  std::string remote_password_;
};

class IOSSH: public wwiv::common::RemoteIO {
public:
  IOSSH(SOCKET socket, Key& key);
  virtual ~IOSSH();

  bool ssh_initalize();

  bool open() override;
  void close(bool temporary) override;
  unsigned char getW() override;
  bool disconnect() override;
  void purgeIn() override;
  unsigned int put(unsigned char ch) override;
  unsigned int read(char *buffer, unsigned int count) override;
  unsigned int write(const char *buffer, unsigned int count, bool bNoTranslation) override;
  bool connected() override;
  bool incoming() override;
  unsigned int GetHandle() const override;
  unsigned int GetDoorHandle() const override;
  void set_binary_mode(bool b) override;
  [[nodiscard]] bool can_probe_terminal() const override {
    return initialized_ && io_ && io_->can_probe_terminal();
  }

private:
  std::thread ssh_receive_thread_;
  std::thread ssh_send_thread_;
  bool initialized_{false};
  std::unique_ptr<wwiv::common::RemoteSocketIO> io_;
  SOCKET ssh_socket_;
  SOCKET plain_socket_;
  SSHSession session_;
};


}
}

#endif  // __INCLUDED_BBS_SSH_H__
