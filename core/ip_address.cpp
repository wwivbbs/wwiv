/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2020-2022, WWIV Software Services           */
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
#include "core/ip_address.h"

#include "core/strings.h"
#include "core/stl.h"
#include <algorithm>
#include <array>
#include <iomanip>
#include <ios>
#include <random>
#include <sstream>
#ifdef _WIN32
#pragma comment(lib, "Ws2_32.lib")
#include "WS2tcpip.h"
#include <ws2def.h>
#elif defined (__OS2__)
#include <sys/socket.h>
#include <arpa/inet.h>
#else
#include <arpa/inet.h>
#include <sys/types.h>
#endif // _WIN32


namespace wwiv::core {

using namespace wwiv::strings;

// Guarantee the size is 16 bytes and we're trivially copyable
// i.e. memcmp works on the class and also standard layout
// so that we can write to disk and back with write/read.
static_assert(sizeof(ip_address) == 16, "ip_address == 16");
static_assert(std::is_trivially_copyable<ip_address>::value == true,
              "ip_address !is_trivially_copyable");
// userrec (sdk/vardec.h) holds an ip_address and is memset and read from
// disk, so keep it trivial.
static_assert(std::is_trivially_default_constructible_v<ip_address>,
              "ip_address !is_trivially_default_constructible");
static_assert(std::is_standard_layout<ip_address>::value == true,
              "ip_address !is_trivially_copyable");

std::ostream& operator<<(std::ostream& os, const ip_address& a) {
  os << a.to_string();
  return os;
}

ip_address::ip_address(const std::array<uint8_t, 16>& data) {
  static_assert(sizeof(data_) == std::tuple_size_v<std::array<uint8_t, 16>>);
  memcpy(data_, data.data(), sizeof(data_));
}

std::string ip_address::to_string() const {
  char buf[255];
#ifdef __OS2__
  // No IPv6 on OS/2: only IPv4-mapped addresses (::ffff:a.b.c.d) can be
  // shown, from their last 4 bytes.
  static constexpr uint8_t kV4MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
  if (memcmp(data_, kV4MappedPrefix, sizeof(kV4MappedPrefix)) != 0) {
    return {};
  }
  const auto* p = inet_ntop(AF_INET, &data_[12], buf, sizeof(buf));
#else
  const auto* p = inet_ntop(AF_INET6, &data_, buf, sizeof(buf));
#endif
  if (p == nullptr) {
    return {};
  }
  std::string s{p};
  if (s.starts_with("::ffff:") && s.find('.') != std::string::npos) {
    // Even though we store it IPv6 internally, display as IPv4
    return s.substr(7);
  }
  return s;
}

bool ip_address::empty() const {
  for (const auto d : data_) {
    if (d != 0) {
      return false;
    }
  }
  return true;
}

bool ip_address::is_ipv4() const {
  static constexpr uint8_t kV4MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
  return memcmp(data_, kV4MappedPrefix, sizeof(kV4MappedPrefix)) == 0;
}

ip_address ip_address::network(int bits) const {
  auto out = *this;
  for (auto i = 0; i < static_cast<int>(sizeof(data_)); i++) {
    const auto keep = std::clamp(bits - i * 8, 0, 8);
    out.data_[i] = static_cast<char>(static_cast<uint8_t>(data_[i]) & (0xff00 >> keep));
  }
  return out;
}

std::optional<ip_address> ip_address::from_string(const std::string& s) { 
  std::array<uint8_t, 16> d{};
  auto addr{s};
  if (s.length() < 2) {
    return std::nullopt;
  }
  if (s.find(':') == std::string::npos) {
    //make this into a ipv6 address for an ipv4 address
    addr = wwiv::strings::StrCat("0:0:0:0:0:FFFF:", s);
  }
#ifdef __OS2__
  // No IPv6 on OS/2: parse the IPv4 address itself (s, not addr, which has
  // the IPv6 prefix added) into the last 4 bytes of an IPv4-mapped address.
  d[10] = 0xff;
  d[11] = 0xff;
  const auto ret = inet_pton(AF_INET, s.c_str(), &d[12]);
#else
  const auto ret = inet_pton(AF_INET6, addr.c_str(), d.data());
#endif
  if (ret != 1) {
    LOG(INFO) << "result code: " << ret;
    return std::nullopt;
  }
  return {ip_address(d)};
}

} // namespace wwiv::core 
