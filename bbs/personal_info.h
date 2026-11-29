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
#ifndef INCLUDED_BBS_PERSONAL_INFO_H
#define INCLUDED_BBS_PERSONAL_INFO_H

#include <optional>
#include <string>

namespace wwiv::common {
class Context;
}

namespace wwiv::bbs {

/**
 * The input and output used by the personal info editor (Defaults, O).  The BBS
 * uses BbsPersonalInfoIo (bout, bin and the sysop log); unit tests supply canned
 * answers.  Whether the caller hung up is read from the Context.
 */
class PersonalInfoIo {
public:
  virtual ~PersonalInfoIo() = default;
  /** Writes text that may contain pipe codes. */
  virtual void out(const std::string& s) = 0;
  virtual void nl() = 0;
  /**
   * Reads one line.  With ANSI, the line starts out as current and Enter keeps it.
   * Without ANSI the line starts empty, so a bare Enter returns an empty string.
   */
  virtual std::string input_text(const std::string& current, int max_len, bool upper) = 0;
  virtual std::string input_phone(const std::string& current, int max_len) = 0;
  /** Reads one of the keys in allowed. */
  virtual char menu_key(const std::string& allowed) = 0;
  virtual void cls() = 0;
  virtual void litebar(const std::string& title) = 0;
  virtual void pause() = 0;
  virtual void sysop_log(const std::string& s) = 0;
  /** Writes the current user record. */
  virtual void save_user() = 0;
};

/** The PersonalInfoIo used on a live BBS session. */
class BbsPersonalInfoIo final : public PersonalInfoIo {
public:
  void out(const std::string& s) override;
  void nl() override;
  std::string input_text(const std::string& current, int max_len, bool upper) override;
  std::string input_phone(const std::string& current, int max_len) override;
  char menu_key(const std::string& allowed) override;
  void cls() override;
  void litebar(const std::string& title) override;
  void pause() override;
  void sysop_log(const std::string& s) override;
  void save_user() override;
};

/**
 * Lets the user view and edit their address, phone and similar personal info.
 * Follows the New User settings: Unused items are hidden, Required items can't
 * be blanked and Optional items can be cleared.
 */
void change_personal_info(wwiv::common::Context& ctx, PersonalInfoIo& io);

// The editors for each item.  Each one edits the field of ctx.u() and returns true
// if the caller changed it.  They leave the user alone if the caller hangs up.
// Not meant to be called outside of change_personal_info() and its tests.
bool edit_real_name(wwiv::common::Context& ctx, PersonalInfoIo& io);
bool edit_street(wwiv::common::Context& ctx, PersonalInfoIo& io);
bool edit_city(wwiv::common::Context& ctx, PersonalInfoIo& io);
bool edit_state(wwiv::common::Context& ctx, PersonalInfoIo& io);
bool edit_zip_code(wwiv::common::Context& ctx, PersonalInfoIo& io);
bool edit_country(wwiv::common::Context& ctx, PersonalInfoIo& io);
bool edit_voice_phone(wwiv::common::Context& ctx, PersonalInfoIo& io);
bool edit_data_phone(wwiv::common::Context& ctx, PersonalInfoIo& io);
bool edit_callsign(wwiv::common::Context& ctx, PersonalInfoIo& io);

} // namespace wwiv::bbs

#endif
