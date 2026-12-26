/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                 Copyright (C)2026, WWIV Software Services              */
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
#ifndef INCLUDED_BBS_ZMODEM_SENDER_H
#define INCLUDED_BBS_ZMODEM_SENDER_H

#include "bbs/prot/crctab.h"
#include "bbs/prot/zmodem.h"
#include "common/remote_io.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

/**
 * For tests: a caller who sends files with Zmodem. Use Application::SetCommForTest to connect it.
 * It sends everything as soon as the BBS starts to receive, without waiting for the replies.
 */
class ZmodemSender final : public wwiv::common::RemoteIO {
public:
  void AddFile(const std::string& name, const std::string& contents) {
    const auto size = static_cast<uint32_t>(contents.size());
    Header(ZFILE, 0);
    Data(name + '\0' + std::to_string(size) + " 0 0 0 1 0" + '\0', ZCRCW);
    Header(ZDATA, 0);
    Data(contents, ZCRCE);
    Header(ZEOF, size);
  }
  /** Call this after adding the files. */
  void Finish() {
    Header(ZFIN, 0);
    // The BBS ignores the rest of what it read along with ZFIN, so this has to come later.
    last_ = "OO";
  }

  bool open() override { return true; }
  void close(bool) override {}
  unsigned char getW() override { return 0; }
  bool disconnect() override { return true; }
  void purgeIn() override {}
  unsigned int put(unsigned char) override { return 1; }
  unsigned int read(char* buffer, unsigned int count) override {
    const auto n = std::min<size_t>(count, to_send_.size());
    std::copy_n(to_send_.begin(), n, buffer);
    to_send_.erase(0, n);
    if (to_send_.empty()) {
      to_send_ = std::exchange(last_, {});
    }
    return static_cast<unsigned int>(n);
  }
  unsigned int write(const char*, unsigned int count, bool) override { return count; }
  bool connected() override { return true; }
  // The BBS uses binary mode only during the transfer, so prompts don't see this.
  bool incoming() override { return binary_mode() && !to_send_.empty(); }
  [[nodiscard]] unsigned int GetHandle() const override { return 0; }

private:
  static uint16_t Crc(const std::string& s) {
    uint16_t crc = 0;
    for (const auto c : s + std::string(2, '\0')) {
      crc = static_cast<uint16_t>(updcrc(static_cast<uint8_t>(c), crc));
    }
    return crc;
  }
  void Escaped(const std::string& s) {
    for (const auto c : s) {
      if ((c & 0x60) == 0) {
        to_send_ += static_cast<char>(ZDLE);
        to_send_ += static_cast<char>(c ^ 0x40);
      } else {
        to_send_ += c;
      }
    }
  }
  void EscapedCrc(const std::string& s) {
    const auto crc = Crc(s);
    Escaped({static_cast<char>(crc >> 8), static_cast<char>(crc & 0xff)});
  }
  void Header(int type, uint32_t n) {
    std::string s(1, static_cast<char>(type));
    for (auto i = 0; i < 4; i++) {
      s += static_cast<char>((n >> (8 * i)) & 0xff);
    }
    to_send_ += {ZPAD, ZDLE, ZBIN};
    Escaped(s);
    EscapedCrc(s);
  }
  void Data(const std::string& s, char frame_end) {
    Escaped(s);
    to_send_ += {ZDLE, frame_end};
    EscapedCrc(s + frame_end);
  }

  std::string to_send_;
  std::string last_;
};

#endif
