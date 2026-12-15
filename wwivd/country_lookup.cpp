/**************************************************************************/
/*                                                                        */
/*                          WWIV BBS Software                             */
/*             Copyright (C)2026, WWIV Software Services             */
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

#include "core/log.h"
#include "core/strings.h"
#include "httplib.h"
#include <nlohmann/json.hpp>
#include <exception>
#include <string>
#include <unordered_map>

using namespace wwiv::strings;

namespace wwiv::wwivd {

bool is_http_cc_server(const std::string& server) {
  return starts_with(server, "http://") || starts_with(server, "https://");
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

int country_code_from_json(const std::string& body) {
  const auto j = nlohmann::json::parse(body, nullptr, false);
  if (j.is_discarded() || !j.is_object()) {
    return 0;
  }
  const auto loc = j.find("location");
  if (loc == j.end() || !loc->is_object()) {
    return 0;
  }
  const auto country = loc->find("country");
  if (country == loc->end() || !country->is_string()) {
    return 0;
  }
  return iso3166_numeric(country->get<std::string>());
}

int get_http_cc(const std::string& address, const std::string& server) {
  // Split "http://host[:port][/prefix]" into the client's base and the path prefix.
  const auto host_start = server.find("://") + 3;
  const auto path_start = server.find('/', host_start);
  const auto base = server.substr(0, path_start);
  auto prefix = path_start == std::string::npos ? std::string() : server.substr(path_start);
  while (!prefix.empty() && prefix.back() == '/') {
    prefix.pop_back();
  }

  try {
    // Throws for an https:// server in a build without OpenSSL.
    httplib::Client cli(base);
    cli.set_connection_timeout(3);
    cli.set_read_timeout(3);
    const auto res = cli.Get(prefix + "/" + address);
    if (!res || res->status != 200) {
      LOG(WARNING) << "CC server lookup failed for: " << address << " at: " << server;
      return 0;
    }
    return country_code_from_json(res->body);
  } catch (const std::exception& e) {
    LOG(WARNING) << "Unable to use CC server: " << server << "; " << e.what();
    return 0;
  }
}

} // namespace wwiv::wwivd
