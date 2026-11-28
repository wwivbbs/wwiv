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
/**************************************************************************/
#include "bbs/personal_info.h"

#include "bbs/bbs.h"
#include "bbs/newuser.h"
#include "bbs/sysoplog.h"
#include "common/com.h"
#include "common/context.h"
#include "common/input.h"
#include "common/output.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/format.h"
#include "sdk/config.h"

#include <functional>
#include <string>
#include <vector>

using namespace wwiv::common;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

namespace wwiv::bbs {

void BbsPersonalInfoIo::out(const std::string& s) { bout.outstr(s); }
void BbsPersonalInfoIo::nl() { bout.nl(); }

std::string BbsPersonalInfoIo::input_text(const std::string& current, int max_len, bool upper) {
  return upper ? bin.input_upper(current, max_len) : bin.input_proper(current, max_len);
}

std::string BbsPersonalInfoIo::input_phone(const std::string& current, int max_len) {
  return bin.input_phonenumber(current, max_len);
}

char BbsPersonalInfoIo::menu_key(const std::string& allowed) { return onek(allowed); }
void BbsPersonalInfoIo::cls() { bout.cls(); }
void BbsPersonalInfoIo::litebar(const std::string& title) { bout.litebar(title); }
void BbsPersonalInfoIo::pause() { bout.pausescr(); }
void BbsPersonalInfoIo::sysop_log(const std::string& s) { sysoplog(s); }
void BbsPersonalInfoIo::save_user() { a()->WriteCurrentUser(); }

namespace {

/**
 * Tells a caller without ANSI what Enter does.  Input1 gives them a plain line input
 * that ignores the current value, so an empty line has to be treated as "keep".
 */
void show_keep_hint(Context& ctx, PersonalInfoIo& io, const std::string& current) {
  if (!ctx.u().ansi() && !current.empty()) {
    io.out(fmt::format("|#9Press Enter to keep [|#2{}|#9].\r\n", current));
  }
}

/**
 * Prompts for a text value that starts out as the current value, so Enter keeps it.
 * Returns std::nullopt if the caller hung up.  An empty value is only accepted
 * when the field is not required.
 */
std::optional<std::string> edit_personal_text(Context& ctx, PersonalInfoIo& io,
                                              const std::string& prompt, const std::string& current,
                                              int max_len, bool upper, bool required,
                                              const std::string& required_msg) {
  while (!ctx.session_context().hangup()) {
    io.nl();
    io.out(prompt);
    show_keep_hint(ctx, io, current);
    io.out("|#2:");
    auto s = io.input_text(current, max_len, upper);
    if (ctx.session_context().hangup()) {
      break;
    }
    if (s.empty() && !ctx.u().ansi()) {
      // Without ANSI the line did not start out as current, so Enter means keep.
      s = current;
    }
    if (!s.empty() || !required) {
      return s;
    }
    io.nl();
    io.out(required_msg);
  }
  return std::nullopt;
}

/**
 * Prompts for a phone number that starts out as the current value, so Enter keeps it.
 * The prompt should not end with the "|#2:" marker, that is added here.
 * Returns std::nullopt if the caller hung up.  An empty value is only accepted
 * when the field is not required.
 */
std::optional<std::string> edit_personal_phone(Context& ctx, PersonalInfoIo& io,
                                               const std::string& prompt,
                                               const std::string& current, bool required) {
  while (!ctx.session_context().hangup()) {
    io.nl();
    io.out(prompt);
    show_keep_hint(ctx, io, current);
    io.out("|#2:");
    auto s = io.input_phone(current, 12);
    if (ctx.session_context().hangup()) {
      break;
    }
    if (s.empty() && !ctx.u().ansi()) {
      s = current;
    }
    if (s.empty() && !required) {
      return s;
    }
    // A value that was not changed is fine even if it is in an old format, so
    // that Enter can always leave the field.
    if (!s.empty() && (s == current || valid_phone(ctx, s))) {
      return s;
    }
    io.nl();
    io.out("|#6Please enter a valid phone number in the correct format.\r\n");
  }
  return std::nullopt;
}

/** One line of the personal info menu. */
struct PersonalInfoItem {
  std::string label;
  // Returns the current value of the field.
  std::function<std::string()> value;
  // Edits the field and returns true if the caller changed it.  Must leave the
  // user record alone if the caller hangs up.
  std::function<bool()> edit;
};

bool is_required(newuser_item_type_t t) { return t == newuser_item_type_t::required; }

bool is_enabled(newuser_item_type_t t) { return t != newuser_item_type_t::unused; }

/**
 * Stores v using set if the caller finished the edit and the value is different from
 * current.  Returns true if it was stored.
 */
bool store_if_changed(Context& ctx, const std::optional<std::string>& v, const std::string& current,
                      void (User::*set)(const std::string&)) {
  if (!v.has_value() || *v == current) {
    return false;
  }
  (ctx.u().*set)(*v);
  return true;
}

} // namespace

bool edit_real_name(Context& ctx, PersonalInfoIo& io) {
  const auto& nc = ctx.config().newuser_config();
  const auto current = ctx.u().real_name_or_empty();
  const auto required = is_required(nc.use_real_name);
  const auto msg = "|#6Sorry, you must enter your FULL real name.\r\n";
  while (!ctx.session_context().hangup()) {
    const auto v = edit_personal_text(ctx, io, "|#3Enter your FULL real name.\r\n", current, 30,
                                      false, required, msg);
    // Same as input_realname(): when first and last name are required, that applies
    // to every name that is entered, not only when a real name is required.  A name
    // that was not changed is left alone so that Enter can always leave the field.
    if (v.has_value() && !v->empty() && *v != current && is_required(nc.first_last_name_required) &&
        !containsFirstAndLastName(*v)) {
      io.nl();
      io.out(msg);
      continue;
    }
    return store_if_changed(ctx, v, current, &User::real_name);
  }
  return false;
}

bool edit_street(Context& ctx, PersonalInfoIo& io) {
  const auto current = ctx.u().street();
  const auto required = is_required(ctx.config().newuser_config().use_address_street);
  return store_if_changed(
      ctx,
      edit_personal_text(ctx, io, "|#3Enter your street address.\r\n", current, 30, false, required,
                         "|#6I'm sorry, you must enter your street address.\r\n"),
      current, &User::street);
}

bool edit_city(Context& ctx, PersonalInfoIo& io) {
  const auto current = ctx.u().city();
  const auto required = is_required(ctx.config().newuser_config().use_address_city_state);
  return store_if_changed(
      ctx,
      edit_personal_text(ctx, io, "|#3Enter your city (i.e San Francisco). \r\n", current, 30,
                         false, required, "|#6I'm sorry, you must enter your city.\r\n"),
      current, &User::city);
}

bool edit_state(Context& ctx, PersonalInfoIo& io) {
  const auto current = ctx.u().state();
  const auto required = is_required(ctx.config().newuser_config().use_address_city_state);
  const std::string prompt = iequals(ctx.u().country(), "CAN")
                                 ? "|#3Enter your province (i.e. QC).\r\n"
                                 : "|#3Enter your state (i.e. CA). \r\n";
  return store_if_changed(
      ctx,
      edit_personal_text(ctx, io, prompt, current, 2, true, required,
                         "|#6I'm sorry, you must enter your state or province.\r\n"),
      current, &User::state);
}

bool edit_zip_code(Context& ctx, PersonalInfoIo& io) {
  const auto current = ctx.u().zip_code();
  const auto required = is_required(ctx.config().newuser_config().use_address_zipcode);
  const auto usa = iequals(ctx.u().country(), "USA");
  const std::string prompt =
      usa ? "|#3Enter your zipcode as #####-#### \r\n" : "|#3Enter your postal code as L#L-#L#\r\n";
  return store_if_changed(ctx,
                          edit_personal_text(ctx, io, prompt, current, usa ? 10 : 7, true, required,
                                             "|#6I'm sorry, you must enter your zipcode.\r\n"),
                          current, &User::zip_code);
}

bool edit_country(Context& ctx, PersonalInfoIo& io) {
  const auto& nc = ctx.config().newuser_config();
  const auto current = ctx.u().country();
  // Enter only means USA when there is no country yet, otherwise it keeps the current one.
  const std::string prompt = current.empty()
                                 ? "|#9Enter your country.  Hit Enter for \"|#1USA|#9\"\r\n"
                                 : "|#9Enter your country (i.e. USA, CAN).\r\n";
  auto v = edit_personal_text(ctx, io, prompt, current, 3, true, false, "");
  // Same as new user signup: an empty country means USA.
  if (v.has_value() && v->empty()) {
    v = "USA";
  }
  if (!store_if_changed(ctx, v, current, &User::country)) {
    return false;
  }
  // The state and postal code formats depend on the country.  There is nothing to
  // warn about if the caller just got the default for a country that was not set.
  if (!current.empty() &&
      (is_enabled(nc.use_address_zipcode) || is_enabled(nc.use_address_city_state))) {
    io.nl();
    io.out("|#9Your country changed, please check your state or province and postal code.\r\n");
    io.pause();
  }
  return true;
}

bool edit_voice_phone(Context& ctx, PersonalInfoIo& io) {
  const auto current = ctx.u().voice_phone();
  const auto required = is_required(ctx.config().newuser_config().use_voice_phone);
  return store_if_changed(
      ctx,
      edit_personal_phone(ctx, io,
                          "|#3Enter your VOICE phone no. in the form:\r\n|#3 ###-###-####\r\n",
                          current, required),
      current, &User::voice_phone);
}

bool edit_data_phone(Context& ctx, PersonalInfoIo& io) {
  const auto current = ctx.u().data_phone();
  const auto required = is_required(ctx.config().newuser_config().use_data_phone);
  const auto voice = ctx.u().voice_phone();
  // Same as new user signup: an empty required data phone defaults to the voice phone.
  const auto use_voice = required && !voice.empty();
  std::string prompt = "|#9Enter your DATA phone no. in the form. \r\n|#9 ###-###-####";
  if (use_voice) {
    if (current.empty()) {
      prompt += fmt::format(" - Press Enter to use [{}].", voice);
    } else if (ctx.u().ansi()) {
      // Enter keeps the current value, the field has to be cleared first.
      prompt += fmt::format(" - Clear the field to use [{}].", voice);
    }
  }
  prompt += "\r\n";
  // Without a voice phone to fall back on, a required data phone is asked for again.
  auto v = edit_personal_phone(ctx, io, prompt, current, required && !use_voice);
  if (use_voice && v.has_value() && v->empty()) {
    v = voice;
  }
  return store_if_changed(ctx, v, current, &User::data_phone);
}

bool edit_callsign(Context& ctx, PersonalInfoIo& io) {
  const auto current = ctx.u().callsign();
  const auto required = is_required(ctx.config().newuser_config().use_callsign);
  return store_if_changed(ctx,
                          edit_personal_text(ctx, io, "|#3Enter your amateur radio callsign.\r\n",
                                             current, 6, true, required,
                                             "|#6I'm sorry, you must enter your callsign.\r\n"),
                          current, &User::callsign);
}

void change_personal_info(Context& ctx, PersonalInfoIo& io) {
  const auto& nc = ctx.config().newuser_config();

  // The same items, and the same Required/Optional/Unused settings, as new user
  // registration.  Birthday and gender are left out on purpose, see the patch notes.
  std::vector<PersonalInfoItem> items;
  auto add = [&](const std::string& label, std::function<std::string()> value,
                 bool (*edit)(Context&, PersonalInfoIo&)) {
    items.push_back({label, std::move(value), [&ctx, &io, edit] { return edit(ctx, io); }});
  };
  // Same rule as input_realname(): the real name is only separate from the
  // handle when aliases are allowed.
  if (is_enabled(nc.use_real_name) && (ctx.config().sysconfig_flags() & sysconfig_allow_alias)) {
    add("Real name", [&ctx] { return ctx.u().real_name_or_empty(); }, edit_real_name);
  }
  if (is_enabled(nc.use_address_street)) {
    add("Street address", [&ctx] { return ctx.u().street(); }, edit_street);
  }
  if (is_enabled(nc.use_address_city_state)) {
    add("City", [&ctx] { return ctx.u().city(); }, edit_city);
    add("State or province", [&ctx] { return ctx.u().state(); }, edit_state);
  }
  if (is_enabled(nc.use_address_zipcode)) {
    add("ZIP or postal code", [&ctx] { return ctx.u().zip_code(); }, edit_zip_code);
  }
  if (is_enabled(nc.use_address_country)) {
    add("Country", [&ctx] { return ctx.u().country(); }, edit_country);
  }
  if (is_enabled(nc.use_voice_phone)) {
    add("Voice phone", [&ctx] { return ctx.u().voice_phone(); }, edit_voice_phone);
  }
  if (is_enabled(nc.use_data_phone)) {
    add("Data phone", [&ctx] { return ctx.u().data_phone(); }, edit_data_phone);
  }
  if (is_enabled(nc.use_callsign)) {
    add("Callsign", [&ctx] { return ctx.u().callsign(); }, edit_callsign);
  }

  if (items.empty()) {
    io.nl();
    io.out("|#6This system does not ask for any personal information.\r\n\n");
    io.pause();
    return;
  }

  auto done = false;
  do {
    io.cls();
    io.litebar("Personal Information");
    std::string allowed("Q");
    for (auto i = 0; i < size_int(items); i++) {
      const auto value = items[i].value();
      io.out(fmt::format("|#1{}|#9) {:<19}: |#2{}\r\n", i + 1, items[i].label,
                         value.empty() ? "|#6(not set)" : value));
      allowed.push_back(static_cast<char>('1' + i));
    }
    io.nl();
    io.out("|#9Item to change or [|#1Q|#9] to quit: |#0");
    const auto ch = io.menu_key(allowed);
    if (ctx.session_context().hangup() || ch == 'Q') {
      done = true;
      continue;
    }
    const auto& item = items.at(ch - '1');
    if (item.edit()) {
      io.save_user();
      io.sysop_log(fmt::format("Changed personal info: {}", item.label));
    }
  } while (!done && !ctx.session_context().hangup());
}

} // namespace wwiv::bbs
