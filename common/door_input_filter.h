/**************************************************************************/
/*                                                                        */
/*                                WWIV Version 5                          */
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
#ifndef INCLUDED_COMMON_DOOR_INPUT_FILTER_H
#define INCLUDED_COMMON_DOOR_INPUT_FILTER_H

#include <cstdint>
#include <optional>

namespace wwiv::common {

// Filters caller input for a non-binary STDIO door. Feed it one byte at a time;
// it keeps its state between calls, so sequences split across reads are handled.
// Binary doors must not use this filter.
class DoorInputFilter {
public:
  // telnet: the caller speaks telnet, so 0xFF introduces a command or a doubled
  // literal 0xFF, and CR NUL and CR LF become CR. Other connections (SSH, local)
  // pass 0xFF, and a NUL or LF after CR, through as data.
  explicit DoorInputFilter(bool telnet) : telnet_(telnet) {}

  // Returns the byte to send to the door, or nullopt to drop this byte.
  std::optional<uint8_t> Filter(uint8_t ch) {
    switch (state_) {
    case State::DATA:
      if (telnet_ && ch == IAC) {
        state_ = State::COMMAND;
        return std::nullopt;
      }
      return Data(ch);

    case State::COMMAND:
      if (ch == IAC) {
        state_ = State::DATA;
        return Data(IAC);
      }
      Command(ch);
      return std::nullopt;

    case State::OPTION:
      state_ = State::DATA;
      return std::nullopt;

    case State::SUBNEGOTIATION:
      if (++subnegotiation_len_ > kMaxSubnegotiation) {
        // A subnegotiation this long was never going to end with IAC SE. Stop
        // waiting so the caller's typing reaches the door again.
        // Run this byte through DATA handling, so an IAC here still starts
        // a command instead of reaching the door.
        state_ = State::DATA;
        return Filter(ch);
      }
      if (ch == IAC) {
        state_ = State::SUBNEGOTIATION_IAC;
      }
      return std::nullopt;

    case State::SUBNEGOTIATION_IAC:
      if (ch == IAC) {
        // Escaped 0xFF inside the subnegotiation.
        state_ = State::SUBNEGOTIATION;
      } else if (ch == SE) {
        state_ = State::DATA;
      } else {
        // Another command interrupted the subnegotiation. Handle that command
        // so the door doesn't lose all further input.
        Command(ch);
      }
      return std::nullopt;
    }
    return std::nullopt;
  }

private:
  static constexpr uint8_t IAC = 255;
  static constexpr uint8_t WILL = 251; // WILL (251) through DONT (254) carry an option byte.
  static constexpr uint8_t DONT = 254;
  static constexpr uint8_t SB = 250;
  static constexpr uint8_t SE = 240;
  // Real subnegotiations (NAWS, terminal type, and the like) are a few dozen
  // bytes at most.
  static constexpr int kMaxSubnegotiation = 1024;

  enum class State { DATA, COMMAND, OPTION, SUBNEGOTIATION, SUBNEGOTIATION_IAC };

  void Command(uint8_t ch) {
    if (ch >= WILL && ch <= DONT) {
      state_ = State::OPTION;
    } else if (ch == SB) {
      state_ = State::SUBNEGOTIATION;
      subnegotiation_len_ = 0;
    } else {
      // Every other command is two bytes (IAC and the command) and is dropped.
      state_ = State::DATA;
    }
  }

  std::optional<uint8_t> Data(uint8_t ch) {
    const bool after_cr = after_cr_;
    // Only telnet tracks CR. SSH and local sessions leave after_cr_ false.
    after_cr_ = telnet_ && ch == '\r';
    if (telnet_ && after_cr && (ch == 0 || ch == '\n')) {
      // RFC 854: CR NUL is a bare carriage return and CR LF is a new line.
      return std::nullopt;
    }
    if (ch == 3) {
      // Ctrl-C is not passed to the door.
      return std::nullopt;
    }
    return ch;
  }

  bool telnet_;
  State state_{State::DATA};
  bool after_cr_{false};
  int subnegotiation_len_{0};
};

} // namespace wwiv::common

#endif
