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
#ifndef INCLUDED_BBS_NEWUSER_H
#define INCLUDED_BBS_NEWUSER_H

#include "sdk/user.h"

#include <optional>
#include <string>

namespace wwiv::common {
class Context;
}

void input_phone();
void input_dataphone();
void input_name();
void input_realname();
bool valid_phone(const std::string& phoneNumber);
/** Same as valid_phone(phoneNumber), using the config and user from ctx. */
bool valid_phone(wwiv::common::Context& ctx, const std::string& phoneNumber);
/** Returns true if name has at least a first and a last name. */
bool containsFirstAndLastName(const std::string& name);
void input_street();
void input_city();
void input_state();
void input_country();
void input_zipcode();
/**
 * Looks up zipcode in the zip-city files, and sets the city, state and country
 * of the current user from it if found. Mode 2 does so without asking or
 * displaying anything.
 */
bool check_zip(const std::string& zipcode, int mode);
void input_sex();
void input_age(wwiv::sdk::User* u);
void input_comptype();
/**
 * detects the screensize and returns true if the caller accepted the 
 * new size.  The userrecord will be updated by the function.
 * 
 */
bool detect_screensize();
void input_screensize();
/**
 * Asks the new user for a password that meets the wwiv.ini password policy.
 * Returns std::nullopt on hangup.
 */
std::optional<std::string> input_pw();
/**
 * Asks for a new password that meets the wwiv.ini password policy, twice
 * if confirm is true. If allow_cancel is true, an empty entry cancels.
 * Returns std::nullopt on hangup or cancel.
 */
std::optional<std::string> input_new_password(bool confirm, bool allow_cancel);
/**
 * Saves password as the current user's hashed password (in userrec::res_gp),
 * replaces the legacy plain text password in the user record with random
 * characters, and writes the user record.
 */
bool save_current_user_password(const std::string& password);
// Logon only: uses the measured screen size for this call, without asking
// and without saving it to the user record.
void use_detected_screensize_for_session();
void input_ansistat();
void input_callsign();
void newuser();




#endif
