/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2026, WWIV Software Services                  */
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
#include "wwivd/country_lookup.h"

#include "core/datetime.h"
#include "core/file.h"
#include "core/log.h"
#include "core/net.h"
#include "core/strings.h"
#include "wwivd/ips.h"

#ifdef WWIVD_HAS_TLS
#include "httplib.h"
// Callers' threads and the IRC link use TLS at the same time, and mbedTLS shares
// some state between connections.
#ifndef MBEDTLS_THREADING_C
#error "mbedTLS needs its locks (the pthreads feature in vcpkg)."
#endif
#endif
#ifdef WWIVD_HAS_MAXMINDDB
#include "core/scope_exit.h"
#include <maxminddb.h>
#endif

#include <algorithm>
#include <chrono>
#include <exception>
#include <ctime>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <unordered_map>
#include <utility>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::strings;

namespace wwiv::wwivd {

namespace {

class DnsCountryLookup final : public CountryLookup {
public:
  explicit DnsCountryLookup(std::string zone) : zone_(std::move(zone)) {}

  int country(const std::string& address) override {
    // These only know IPv4 addresses.
    return address.find(':') == std::string::npos ? get_dns_cc(address, zone_) : 0;
  }

private:
  const std::string zone_;
};

#ifdef WWIVD_HAS_MAXMINDDB
class DatabaseCountryLookup final : public CountryLookup {
public:
  explicit DatabaseCountryLookup(std::filesystem::path file) : file_(std::move(file)) {}

  // Opens the file each time, which is quick since it's memory mapped. That way
  // a new version is used at once, and Windows lets the sysop replace it.
  int country(const std::string& address) override {
    MMDB_s db{};
    if (const auto status = MMDB_open(file_.string().c_str(), MMDB_MODE_MMAP, &db);
        status != MMDB_SUCCESS) {
      LOG(ERROR) << "Unable to open country database: " << file_ << "; " << MMDB_strerror(status);
      return 0;
    }
    auto at_exit = finally([&db] { MMDB_close(&db); });

    auto address_error = 0;
    auto status = MMDB_SUCCESS;
    auto result = MMDB_lookup_string(&db, address.c_str(), &address_error, &status);
    if (address_error != 0 || status != MMDB_SUCCESS) {
      LOG(WARNING) << "Unable to look up " << address << " in country database: " << file_ << "; "
                   << (status != MMDB_SUCCESS ? MMDB_strerror(status) : "bad address");
      return 0;
    }
    if (!result.found_entry) {
      return 0;
    }
    // MaxMind's layout, which most use, and then IPinfo's.
    MMDB_entry_data_s data{};
    if (MMDB_get_value(&result.entry, &data, "country", "iso_code", nullptr) != MMDB_SUCCESS ||
        !data.has_data) {
      if (MMDB_get_value(&result.entry, &data, "country_code", nullptr) != MMDB_SUCCESS) {
        return 0;
      }
    }
    if (!data.has_data || data.type != MMDB_DATA_TYPE_UTF8_STRING) {
      return 0;
    }
    return iso3166_numeric(std::string(data.utf8_string, data.data_size));
  }

private:
  const std::filesystem::path file_;
};
#endif

#ifdef WWIVD_HAS_TLS
class WebCountryLookup final : public CountryLookup {
public:
  WebCountryLookup(country_web_service_t service, Clock& clock)
      : service_(std::move(service)), clock_(clock) {}

  int country(const std::string& address) override {
    const auto key = IpBlockKey(address);
    const auto now = clock_.Now().to_time_t();
    {
      std::lock_guard lock(mu_);
      if (const auto it = known_.find(key); it != known_.end() && now < it->second.expires) {
        return it->second.country;
      }
      if (now < retry_after_) {
        return 0;
      }
    }

    // Not under the lock, so a slow answer only holds up this caller.
    const auto country = ask(address);
    std::lock_guard lock(mu_);
    if (!country) {
      retry_after_ = now + RETRY_SECONDS;
      return 0;
    }
    if (known_.size() >= MAX_KNOWN) {
      known_.clear();
    }
    known_[key] = {*country, now + KEEP_SECONDS};
    return *country;
  }

private:
  static constexpr time_t KEEP_SECONDS = 24 * 60 * 60;
  // After a failure, so that callers don't all wait for a service that's down.
  static constexpr time_t RETRY_SECONDS = 60;
  static constexpr std::size_t MAX_KNOWN = 10000;

  struct known_t {
    int country{0};
    time_t expires{0};
  };

  // Returns nullopt if the service isn't answering, or is refusing us.
  std::optional<int> ask(const std::string& address) const {
    try {
      httplib::Client client(service_.server);
      client.set_connection_timeout(3);
      client.set_read_timeout(3);
      client.set_max_timeout(std::chrono::seconds(5));
      const auto res = client.Get(service_.path + address);
      if (!res) {
        LOG(WARNING) << "Unable to look up a country with " << service_.name << ": "
                     << httplib::to_string(res.error());
        return std::nullopt;
      }
      if (res->status == 404) {
        // It doesn't know this address.
        return 0;
      }
      if (res->status != 200) {
        LOG(WARNING) << "Unable to look up a country with " << service_.name << ": HTTP status "
                     << res->status;
        return std::nullopt;
      }
      const auto json = nlohmann::json::parse(res->body);
      return iso3166_numeric(
          json.value(nlohmann::json::json_pointer(service_.country), std::string{}));
    } catch (const std::exception& e) {
      LOG(WARNING) << "Unable to look up a country with " << service_.name << ": " << e.what();
      return std::nullopt;
    }
  }

  const country_web_service_t service_;
  Clock& clock_;
  // Guards the rest.
  std::mutex mu_;
  std::unordered_map<std::string, known_t> known_;
  time_t retry_after_{0};
};
#endif

} // namespace

std::unique_ptr<CountryLookup> create_database_lookup(const std::filesystem::path& file) {
#ifdef WWIVD_HAS_MAXMINDDB
  if (!File::Exists(file)) {
    // Not fatal: it's used once it's there.
    LOG(ERROR) << "The country database doesn't exist: " << file;
  }
  return std::make_unique<DatabaseCountryLookup>(file);
#else
  LOG(ERROR) << "This wwivd can't read country databases: " << file;
  return {};
#endif
}

std::unique_ptr<CountryLookup> create_web_lookup(const country_web_service_t& service,
                                                 Clock& clock) {
#ifdef WWIVD_HAS_TLS
  return std::make_unique<WebCountryLookup>(service, clock);
#else
  (void)clock;
  LOG(ERROR) << "This wwivd can't use web services to look up countries: " << service.name;
  return {};
#endif
}

std::unique_ptr<CountryLookup> create_country_lookup(const wwivd_blocking_t& b,
                                                     const std::filesystem::path& root,
                                                     Clock& clock) {
  if (b.country_lookup == "off" || b.country_lookup.empty() || b.block_cc_countries.empty()) {
    return {};
  }
  LOG(INFO) << "Looking up callers' countries with: " << b.country_lookup;
  if (b.country_lookup == "dns") {
    if (b.dns_cc_server.empty()) {
      LOG(ERROR) << "Not blocking countries, since there's no DNS server to look them up with.";
      return {};
    }
    return std::make_unique<DnsCountryLookup>(b.dns_cc_server);
  }
  if (b.country_lookup == "database") {
    if (b.country_database.empty()) {
      LOG(ERROR) << "Not blocking countries, since there's no country database file set.";
      return {};
    }
    return create_database_lookup(File::absolute(root, b.country_database));
  }
  const auto& services = country_web_services();
  const auto it = std::ranges::find(services, b.country_lookup, &country_web_service_t::id);
  if (it == services.end()) {
    LOG(ERROR) << "Not blocking countries, since this isn't a way to look them up: "
               << b.country_lookup;
    return {};
  }
  return create_web_lookup(*it, clock);
}

int iso3166_numeric(const std::string& alpha2) {
  static const std::unordered_map<std::string, int> codes{
      {"AD", 20}, {"AE", 784}, {"AF", 4}, {"AG", 28}, {"AI", 660}, {"AL", 8}, {"AM", 51},
      {"AO", 24}, {"AQ", 10}, {"AR", 32}, {"AS", 16}, {"AT", 40}, {"AU", 36}, {"AW", 533},
      {"AX", 248}, {"AZ", 31}, {"BA", 70}, {"BB", 52}, {"BD", 50}, {"BE", 56}, {"BF", 854},
      {"BG", 100}, {"BH", 48}, {"BI", 108}, {"BJ", 204}, {"BL", 652}, {"BM", 60}, {"BN", 96},
      {"BO", 68}, {"BQ", 535}, {"BR", 76}, {"BS", 44}, {"BT", 64}, {"BV", 74}, {"BW", 72},
      {"BY", 112}, {"BZ", 84}, {"CA", 124}, {"CC", 166}, {"CD", 180}, {"CF", 140}, {"CG", 178},
      {"CH", 756}, {"CI", 384}, {"CK", 184}, {"CL", 152}, {"CM", 120}, {"CN", 156}, {"CO", 170},
      {"CR", 188}, {"CU", 192}, {"CV", 132}, {"CW", 531}, {"CX", 162}, {"CY", 196}, {"CZ", 203},
      {"DE", 276}, {"DJ", 262}, {"DK", 208}, {"DM", 212}, {"DO", 214}, {"DZ", 12}, {"EC", 218},
      {"EE", 233}, {"EG", 818}, {"EH", 732}, {"ER", 232}, {"ES", 724}, {"ET", 231}, {"FI", 246},
      {"FJ", 242}, {"FK", 238}, {"FM", 583}, {"FO", 234}, {"FR", 250}, {"GA", 266}, {"GB", 826},
      {"GD", 308}, {"GE", 268}, {"GF", 254}, {"GG", 831}, {"GH", 288}, {"GI", 292}, {"GL", 304},
      {"GM", 270}, {"GN", 324}, {"GP", 312}, {"GQ", 226}, {"GR", 300}, {"GS", 239}, {"GT", 320},
      {"GU", 316}, {"GW", 624}, {"GY", 328}, {"HK", 344}, {"HM", 334}, {"HN", 340}, {"HR", 191},
      {"HT", 332}, {"HU", 348}, {"ID", 360}, {"IE", 372}, {"IL", 376}, {"IM", 833}, {"IN", 356},
      {"IO", 86}, {"IQ", 368}, {"IR", 364}, {"IS", 352}, {"IT", 380}, {"JE", 832}, {"JM", 388},
      {"JO", 400}, {"JP", 392}, {"KE", 404}, {"KG", 417}, {"KH", 116}, {"KI", 296}, {"KM", 174},
      {"KN", 659}, {"KP", 408}, {"KR", 410}, {"KW", 414}, {"KY", 136}, {"KZ", 398}, {"LA", 418},
      {"LB", 422}, {"LC", 662}, {"LI", 438}, {"LK", 144}, {"LR", 430}, {"LS", 426}, {"LT", 440},
      {"LU", 442}, {"LV", 428}, {"LY", 434}, {"MA", 504}, {"MC", 492}, {"MD", 498}, {"ME", 499},
      {"MF", 663}, {"MG", 450}, {"MH", 584}, {"MK", 807}, {"ML", 466}, {"MM", 104}, {"MN", 496},
      {"MO", 446}, {"MP", 580}, {"MQ", 474}, {"MR", 478}, {"MS", 500}, {"MT", 470}, {"MU", 480},
      {"MV", 462}, {"MW", 454}, {"MX", 484}, {"MY", 458}, {"MZ", 508}, {"NA", 516}, {"NC", 540},
      {"NE", 562}, {"NF", 574}, {"NG", 566}, {"NI", 558}, {"NL", 528}, {"NO", 578}, {"NP", 524},
      {"NR", 520}, {"NU", 570}, {"NZ", 554}, {"OM", 512}, {"PA", 591}, {"PE", 604}, {"PF", 258},
      {"PG", 598}, {"PH", 608}, {"PK", 586}, {"PL", 616}, {"PM", 666}, {"PN", 612}, {"PR", 630},
      {"PS", 275}, {"PT", 620}, {"PW", 585}, {"PY", 600}, {"QA", 634}, {"RE", 638}, {"RO", 642},
      {"RS", 688}, {"RU", 643}, {"RW", 646}, {"SA", 682}, {"SB", 90}, {"SC", 690}, {"SD", 729},
      {"SE", 752}, {"SG", 702}, {"SH", 654}, {"SI", 705}, {"SJ", 744}, {"SK", 703}, {"SL", 694},
      {"SM", 674}, {"SN", 686}, {"SO", 706}, {"SR", 740}, {"SS", 728}, {"ST", 678}, {"SV", 222},
      {"SX", 534}, {"SY", 760}, {"SZ", 748}, {"TC", 796}, {"TD", 148}, {"TF", 260}, {"TG", 768},
      {"TH", 764}, {"TJ", 762}, {"TK", 772}, {"TL", 626}, {"TM", 795}, {"TN", 788}, {"TO", 776},
      {"TR", 792}, {"TT", 780}, {"TV", 798}, {"TW", 158}, {"TZ", 834}, {"UA", 804}, {"UG", 800},
      {"UM", 581}, {"US", 840}, {"UY", 858}, {"UZ", 860}, {"VA", 336}, {"VC", 670}, {"VE", 862},
      {"VG", 92}, {"VI", 850}, {"VN", 704}, {"VU", 548}, {"WF", 876}, {"WS", 882}, {"YE", 887},
      {"YT", 175}, {"ZA", 710}, {"ZM", 894}, {"ZW", 716}};
  const auto it = codes.find(ToStringUpperCase(alpha2));
  return it == codes.end() ? 0 : it->second;
}

} // namespace wwiv::wwivd
