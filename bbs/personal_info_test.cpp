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

#include "bbs/bbs_helper.h"
#include "common/context.h"
#include "sdk/config.h"
#include "sdk/user.h"

#include "gtest/gtest.h"

#include <deque>
#include <string>
#include <vector>

using namespace wwiv::bbs;
using namespace wwiv::sdk;

namespace {

/**
 * Plays back the answers a caller would type.  kKeep is a bare Enter on a field
 * that starts out as the current value: with ANSI that returns the current value,
 * without ANSI the line starts empty so it returns an empty string, like Input1.
 */
class FakeIo : public PersonalInfoIo {
public:
  static constexpr auto kKeep = "<keep>";

  FakeIo(bool ansi, std::deque<std::string> answers) : ansi_(ansi), answers_(std::move(answers)) {}

  void out(const std::string& s) override { output += s; }
  void nl() override {}
  std::string input_text(const std::string& current, int, bool) override { return next(current); }
  std::string input_phone(const std::string& current, int) override { return next(current); }
  char menu_key(const std::string&) override { return 'Q'; }
  void cls() override {}
  void litebar(const std::string&) override {}
  void pause() override { ++pauses; }
  void sysop_log(const std::string&) override {}
  void save_user() override { ++saves; }

  std::string output;
  int pauses{0};
  int saves{0};
  int prompts{0};

private:
  std::string next(const std::string& current) {
    ++prompts;
    if (answers_.empty()) {
      ADD_FAILURE() << "The editor asked for more input than the test supplied.\n" << output;
      return current;
    }
    auto a = answers_.front();
    answers_.pop_front();
    if (a == kKeep) {
      return ansi_ ? current : "";
    }
    return a;
  }

  bool ansi_;
  std::deque<std::string> answers_;
};

} // namespace

class PersonalInfoTest : public ::testing::Test {
protected:
  void SetUp() override { helper.SetUp(); }
  void Ansi(bool ansi) {
    if (ansi) {
      helper.user()->set_flag(User::flag_ansi);
    } else {
      helper.user()->clear_flag(User::flag_ansi);
    }
  }
  [[nodiscard]] auto& nc() { return helper.config().newuser_config(); }
  [[nodiscard]] auto& ctx() { return helper.context(); }

  BbsHelper helper{};
};

static constexpr auto kKeep = FakeIo::kKeep;

// Without ANSI the line starts empty, Enter has to keep an optional street.
TEST_F(PersonalInfoTest, NoAnsiEnterKeepsOptionalText) {
  Ansi(false);
  nc().use_address_street = newuser_item_type_t::optional;
  helper.user()->street("1 Main St");
  FakeIo io(false, {kKeep});
  EXPECT_FALSE(edit_street(ctx(), io));
  EXPECT_EQ("1 Main St", helper.user()->street());
  EXPECT_NE(std::string::npos, io.output.find("Press Enter to keep"));
}

TEST_F(PersonalInfoTest, NoAnsiTypedValueReplacesText) {
  Ansi(false);
  helper.user()->street("1 Main St");
  FakeIo io(false, {"2 Oak Ave"});
  EXPECT_TRUE(edit_street(ctx(), io));
  EXPECT_EQ("2 Oak Ave", helper.user()->street());
}

TEST_F(PersonalInfoTest, AnsiEnterKeepsOptionalText) {
  Ansi(true);
  nc().use_callsign = newuser_item_type_t::optional;
  helper.user()->callsign("W1AW");
  FakeIo io(true, {kKeep});
  EXPECT_FALSE(edit_callsign(ctx(), io));
  EXPECT_EQ("W1AW", helper.user()->callsign());
  EXPECT_EQ(std::string::npos, io.output.find("Press Enter to keep"));
}

// With ANSI the caller can still clear an optional field.
TEST_F(PersonalInfoTest, AnsiClearsOptionalText) {
  Ansi(true);
  nc().use_callsign = newuser_item_type_t::optional;
  helper.user()->callsign("W1AW");
  FakeIo io(true, {""});
  EXPECT_TRUE(edit_callsign(ctx(), io));
  EXPECT_EQ("", helper.user()->callsign());
}

TEST_F(PersonalInfoTest, RequiredTextIsAskedForAgain) {
  Ansi(true);
  nc().use_address_city_state = newuser_item_type_t::required;
  helper.user()->city("Reno");
  FakeIo io(true, {"", "Sparks"});
  EXPECT_TRUE(edit_city(ctx(), io));
  EXPECT_EQ("Sparks", helper.user()->city());
  EXPECT_EQ(2, io.prompts);
  EXPECT_NE(std::string::npos, io.output.find("you must enter your city"));
}

// The case from the review: a non-ANSI caller from Canada presses Enter.
TEST_F(PersonalInfoTest, NoAnsiEnterKeepsCountry) {
  Ansi(false);
  helper.user()->country("CAN");
  FakeIo io(false, {kKeep});
  EXPECT_FALSE(edit_country(ctx(), io));
  EXPECT_EQ("CAN", helper.user()->country());
  EXPECT_EQ(0, io.pauses);
}

TEST_F(PersonalInfoTest, CountryChangeWarnsAboutStateAndZip) {
  Ansi(true);
  helper.user()->country("CAN");
  FakeIo io(true, {"USA"});
  EXPECT_TRUE(edit_country(ctx(), io));
  EXPECT_EQ("USA", helper.user()->country());
  EXPECT_NE(std::string::npos, io.output.find("Your country changed"));
  EXPECT_EQ(1, io.pauses);
}

// An empty country becomes USA like in new user signup, but nothing is said about a change.
TEST_F(PersonalInfoTest, EmptyCountryBecomesUsaWithoutWarning) {
  for (const auto ansi : {true, false}) {
    Ansi(ansi);
    helper.user()->country("");
    FakeIo io(ansi, {kKeep});
    EXPECT_TRUE(edit_country(ctx(), io));
    EXPECT_EQ("USA", helper.user()->country());
    EXPECT_EQ(std::string::npos, io.output.find("Your country changed"));
    EXPECT_EQ(0, io.pauses);
  }
}

TEST_F(PersonalInfoTest, NoAnsiEnterKeepsOptionalVoicePhone) {
  Ansi(false);
  nc().use_voice_phone = newuser_item_type_t::optional;
  helper.user()->voice_phone("555-123-4567");
  FakeIo io(false, {kKeep});
  EXPECT_FALSE(edit_voice_phone(ctx(), io));
  EXPECT_EQ("555-123-4567", helper.user()->voice_phone());
}

TEST_F(PersonalInfoTest, VoicePhoneMustBeValid) {
  Ansi(true);
  helper.user()->country("USA");
  helper.user()->voice_phone("555-123-4567");
  FakeIo io(true, {"12345", "555-987-6543"});
  EXPECT_TRUE(edit_voice_phone(ctx(), io));
  EXPECT_EQ("555-987-6543", helper.user()->voice_phone());
  EXPECT_NE(std::string::npos, io.output.find("valid phone number"));
}

// A phone number in an old format that was not changed can be left with Enter.
TEST_F(PersonalInfoTest, UnchangedInvalidPhoneIsAccepted) {
  Ansi(false);
  helper.user()->country("USA");
  nc().use_voice_phone = newuser_item_type_t::required;
  helper.user()->voice_phone("5551234");
  FakeIo io(false, {kKeep});
  EXPECT_FALSE(edit_voice_phone(ctx(), io));
  EXPECT_EQ(1, io.prompts);
  EXPECT_EQ("5551234", helper.user()->voice_phone());
}

TEST_F(PersonalInfoTest, NoAnsiEnterKeepsRequiredDataPhone) {
  Ansi(false);
  helper.user()->country("USA");
  nc().use_data_phone = newuser_item_type_t::required;
  helper.user()->voice_phone("555-123-4567");
  helper.user()->data_phone("555-222-3333");
  FakeIo io(false, {kKeep});
  EXPECT_FALSE(edit_data_phone(ctx(), io));
  EXPECT_EQ("555-222-3333", helper.user()->data_phone());
}

// The hint about the voice phone is only true when the data phone is empty.
TEST_F(PersonalInfoTest, DataPhoneHintOnlyWhenEmpty) {
  Ansi(true);
  helper.user()->country("USA");
  nc().use_data_phone = newuser_item_type_t::required;
  helper.user()->voice_phone("555-123-4567");

  helper.user()->data_phone("");
  FakeIo empty(true, {kKeep});
  EXPECT_TRUE(edit_data_phone(ctx(), empty));
  EXPECT_EQ("555-123-4567", helper.user()->data_phone());
  EXPECT_NE(std::string::npos, empty.output.find("Press Enter to use [555-123-4567]"));

  helper.user()->data_phone("555-222-3333");
  FakeIo set(true, {kKeep});
  EXPECT_FALSE(edit_data_phone(ctx(), set));
  EXPECT_EQ("555-222-3333", helper.user()->data_phone());
  EXPECT_EQ(std::string::npos, set.output.find("Press Enter to use"));
  EXPECT_NE(std::string::npos, set.output.find("Clear the field to use [555-123-4567]"));

  // Clearing the field uses the voice phone, as the hint says.
  FakeIo cleared(true, {""});
  EXPECT_TRUE(edit_data_phone(ctx(), cleared));
  EXPECT_EQ("555-123-4567", helper.user()->data_phone());
}

TEST_F(PersonalInfoTest, OptionalDataPhoneCanBeCleared) {
  Ansi(true);
  nc().use_data_phone = newuser_item_type_t::optional;
  helper.user()->data_phone("555-222-3333");
  FakeIo io(true, {""});
  EXPECT_TRUE(edit_data_phone(ctx(), io));
  EXPECT_EQ("", helper.user()->data_phone());
}

// With no voice phone to fall back on, a required data phone is asked for again.
TEST_F(PersonalInfoTest, RequiredDataPhoneWithoutVoicePhoneIsAskedForAgain) {
  Ansi(true);
  helper.user()->country("USA");
  nc().use_data_phone = newuser_item_type_t::required;
  helper.user()->voice_phone("");
  helper.user()->data_phone("555-222-3333");
  FakeIo io(true, {"", "555-444-5555"});
  EXPECT_TRUE(edit_data_phone(ctx(), io));
  EXPECT_EQ("555-444-5555", helper.user()->data_phone());
  EXPECT_EQ(2, io.prompts);
  EXPECT_NE(std::string::npos, io.output.find("valid phone number"));
}

// Signup checks first and last name whenever it asks, so an optional real name does too.
TEST_F(PersonalInfoTest, OptionalRealNameStillNeedsFirstAndLastName) {
  Ansi(true);
  nc().use_real_name = newuser_item_type_t::optional;
  nc().first_last_name_required = newuser_item_type_t::required;
  helper.user()->real_name("Jane Doe");
  FakeIo io(true, {"Bob", "Bob Smith"});
  EXPECT_TRUE(edit_real_name(ctx(), io));
  EXPECT_EQ("Bob Smith", helper.user()->real_name_or_empty());
  EXPECT_EQ(2, io.prompts);
}

TEST_F(PersonalInfoTest, OptionalRealNameCanBeCleared) {
  Ansi(true);
  nc().use_real_name = newuser_item_type_t::optional;
  nc().first_last_name_required = newuser_item_type_t::required;
  helper.user()->real_name("Jane Doe");
  FakeIo io(true, {""});
  EXPECT_TRUE(edit_real_name(ctx(), io));
  EXPECT_EQ("", helper.user()->real_name_or_empty());
}

TEST_F(PersonalInfoTest, SingleWordRealNameAllowedWhenNotRequired) {
  Ansi(true);
  nc().use_real_name = newuser_item_type_t::optional;
  nc().first_last_name_required = newuser_item_type_t::optional;
  helper.user()->real_name("Jane Doe");
  FakeIo io(true, {"Bob"});
  EXPECT_TRUE(edit_real_name(ctx(), io));
  EXPECT_EQ("Bob", helper.user()->real_name_or_empty());
}

// An old single word name that was not changed can be left with Enter.
TEST_F(PersonalInfoTest, UnchangedRealNameIsAccepted) {
  Ansi(false);
  nc().use_real_name = newuser_item_type_t::required;
  nc().first_last_name_required = newuser_item_type_t::required;
  helper.user()->real_name("Bob");
  FakeIo io(false, {kKeep});
  EXPECT_FALSE(edit_real_name(ctx(), io));
  EXPECT_EQ(1, io.prompts);
  EXPECT_EQ("Bob", helper.user()->real_name_or_empty());
}

// Hanging up in the middle of an edit saves nothing.
TEST_F(PersonalInfoTest, HangupChangesNothing) {
  class HangupIo : public FakeIo {
  public:
    HangupIo(wwiv::common::SessionContext& sess) : FakeIo(true, {}), sess_(sess) {}
    std::string input_text(const std::string&, int, bool) override {
      sess_.hangup(true);
      return "Elsewhere";
    }
    wwiv::common::SessionContext& sess_;
  };
  Ansi(true);
  helper.user()->city("Reno");
  HangupIo io(helper.sess());
  EXPECT_FALSE(edit_city(ctx(), io));
  EXPECT_EQ("Reno", helper.user()->city());
}

// The menu shows only the items that are not Unused, and quits on Q.
TEST_F(PersonalInfoTest, MenuListsOnlyEnabledItems) {
  Ansi(true);
  nc().use_real_name = newuser_item_type_t::unused;
  nc().use_address_street = newuser_item_type_t::unused;
  nc().use_address_city_state = newuser_item_type_t::optional;
  nc().use_address_zipcode = newuser_item_type_t::unused;
  nc().use_address_country = newuser_item_type_t::unused;
  nc().use_voice_phone = newuser_item_type_t::unused;
  nc().use_data_phone = newuser_item_type_t::unused;
  nc().use_callsign = newuser_item_type_t::optional;
  helper.user()->city("Reno");
  FakeIo io(true, {});
  change_personal_info(ctx(), io);
  EXPECT_NE(std::string::npos, io.output.find("City"));
  EXPECT_NE(std::string::npos, io.output.find("State or province"));
  EXPECT_NE(std::string::npos, io.output.find("Callsign"));
  EXPECT_EQ(std::string::npos, io.output.find("Street address"));
  EXPECT_EQ(std::string::npos, io.output.find("Voice phone"));
  EXPECT_EQ(0, io.saves);
}

TEST_F(PersonalInfoTest, MenuWithNoItemsSaysSo) {
  Ansi(true);
  nc().use_real_name = newuser_item_type_t::unused;
  nc().use_address_street = newuser_item_type_t::unused;
  nc().use_address_city_state = newuser_item_type_t::unused;
  nc().use_address_zipcode = newuser_item_type_t::unused;
  nc().use_address_country = newuser_item_type_t::unused;
  nc().use_voice_phone = newuser_item_type_t::unused;
  nc().use_data_phone = newuser_item_type_t::unused;
  nc().use_callsign = newuser_item_type_t::unused;
  FakeIo io(true, {});
  change_personal_info(ctx(), io);
  EXPECT_NE(std::string::npos, io.output.find("does not ask for any personal information"));
  EXPECT_EQ(1, io.pauses);
}
