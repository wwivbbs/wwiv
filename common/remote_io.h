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

#ifndef INCLUDED_COMMON_REMOTE_IO_H
#define INCLUDED_COMMON_REMOTE_IO_H

#include <optional>
#include <string>

namespace wwiv::common {

  enum class CommunicationType {
  NONE,
  TELNET,
  SSH,
  STDIO,
  PIPE
};

/** Information about the remote session. */
class RemoteInfo {
public:
  void clear() {
    address.clear();
    address_name.clear();
    username.clear();
    password.clear();
  }

  std::string address;
  std::string address_name;
  std::string username;
  std::string password;
};

struct ScreenPos {
  int x{0};
  int y{0};
};

/**
 * Base Communication Class.
 */
class RemoteIO {
 public:
  RemoteIO() = default;
  virtual ~RemoteIO() = default;

  virtual bool open() = 0;
  virtual void close(bool temporary) = 0;
  virtual unsigned char getW() = 0;
  virtual bool disconnect() = 0;
  virtual void purgeIn() = 0;
  virtual unsigned int put(unsigned char ch) = 0;
  virtual unsigned int read(char *buffer, unsigned int count) = 0;
  virtual unsigned int write(const char *buffer, unsigned int count, bool bNoTranslation = false) = 0;
  virtual bool connected() = 0;
  virtual bool incoming() = 0;

  [[nodiscard]] virtual unsigned int GetHandle() const = 0;
  [[nodiscard]] virtual unsigned int GetDoorHandle() const { return GetHandle(); }

  // True if the caller's connection carries telnet commands (IAC sequences).
  // False for SSH and local sessions.
  [[nodiscard]] virtual bool is_telnet() const { return false; }

  virtual void set_binary_mode(bool b);
  [[nodiscard]] bool binary_mode() const { return binary_mode_; }

  virtual RemoteInfo& remote_info() { return remote_info_; }

  virtual std::optional<ScreenPos> screen_position();

  /**
   * True if this connection can send terminal queries and read the replies
   * byte by byte with getW(), as ProbeTerminal() does at logon. Connections
   * that can't fall back to screen_position().
   */
  [[nodiscard]] virtual bool can_probe_terminal() const { return false; }

protected:
  bool binary_mode_{false};

  static std::string GetLastErrorText();

private:
  // used by the GetLastErrorText() method
  static std::string error_text_;
  RemoteInfo remote_info_;
};

// Turns binary mode on (when enable is true) for its lifetime, then restores
// the mode it found.
class ScopedBinaryMode {
public:
  explicit ScopedBinaryMode(RemoteIO& io, bool enable = true)
      : io_(io), saved_(io.binary_mode()) {
    if (enable) {
      io_.set_binary_mode(true);
    }
  }
  ~ScopedBinaryMode() { io_.set_binary_mode(saved_); }
  ScopedBinaryMode(const ScopedBinaryMode&) = delete;
  ScopedBinaryMode& operator=(const ScopedBinaryMode&) = delete;

private:
  RemoteIO& io_;
  const bool saved_;
};


} // namespace wwiv::common

#endif
