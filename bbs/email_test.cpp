/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*              Copyright (C)2014-2022, WWIV Software Services            */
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
#include "gtest/gtest.h"

#include "bbs/bbsutl1.h"
#include "bbs/email.h"


TEST(EmailTest, Smoke) {
  EXPECT_EQ("1", fixup_user_entered_email("1"));
  EXPECT_EQ("1@1", fixup_user_entered_email("1@1"));
  EXPECT_EQ("1@1.WWIVNET", fixup_user_entered_email("1@1.WWIVNET"));

  EXPECT_EQ("rushfan@wwiv.us @32767", fixup_user_entered_email("rushfan@wwiv.us @32767"));
  EXPECT_EQ("rushfan@wwiv.us @32767", fixup_user_entered_email("rushfan@wwiv.us"));
  EXPECT_EQ("rushfan (1:1/100) @32765", fixup_user_entered_email("rushfan (1:1/100)"));
  EXPECT_EQ("rushfan (1:1/100) @32765", fixup_user_entered_email("rushfan (1:1/100) @32765"));
}

TEST(FtnEmailInputTest, BareAddress) {
  for (const auto* in : {"1:13/0", "1:13/0.1", "1:13/0@fidonet", "  1:13/0  "}) {
    const auto r = parse_ftn_email_input(in);
    ASSERT_TRUE(r.has_value()) << in;
    EXPECT_TRUE(r->recipient_name.empty()) << in;
    EXPECT_FALSE(r->legacy) << in;
    EXPECT_EQ(1, r->address.zone()) << in;
    EXPECT_EQ(13, r->address.net()) << in;
    EXPECT_EQ(0, r->address.node()) << in;
  }
  EXPECT_EQ(1, parse_ftn_email_input("1:13/0.1")->address.point());
  EXPECT_EQ("fidonet", parse_ftn_email_input("1:13/0@fidonet")->address.domain());
}

TEST(FtnEmailInputTest, NameAndAddress) {
  for (const auto* in : {"Michael Luko @ 1:13/0", "Michael Luko@1:13/0",
                         "Michael Luko (1:13/0)", "Michael Luko (1:13/0) "}) {
    const auto r = parse_ftn_email_input(in);
    ASSERT_TRUE(r.has_value()) << in;
    EXPECT_EQ("Michael Luko", r->recipient_name) << in;
    EXPECT_EQ("1:13/0", r->address.as_string(true, true)) << in;
    EXPECT_FALSE(r->legacy) << in;
  }
  const auto area = parse_ftn_email_input("AreaFix @ 1:229/426");
  ASSERT_TRUE(area.has_value());
  EXPECT_EQ("AreaFix", area->recipient_name);
  EXPECT_EQ("1:229/426", area->address.as_string());

  const auto dom = parse_ftn_email_input("Bob @ 2:240/100@othernet");
  ASSERT_TRUE(dom.has_value());
  EXPECT_EQ("Bob", dom->recipient_name);
  EXPECT_EQ("othernet", dom->address.domain());
}

TEST(FtnEmailInputTest, LegacySyntax) {
  for (const auto* in : {"Michael Luko (1:13/0)@32765", "Michael Luko (1:13/0) @32765"}) {
    const auto r = parse_ftn_email_input(in);
    ASSERT_TRUE(r.has_value()) << in;
    EXPECT_TRUE(r->legacy) << in;
    EXPECT_EQ("Michael Luko", r->recipient_name) << in;
    EXPECT_EQ("1:13/0", r->address.as_string()) << in;
  }
  // Legacy fixup output is unchanged.
  EXPECT_EQ("rushfan (1:1/100) @32765", fixup_user_entered_email("rushfan (1:1/100)"));
}

TEST(FtnEmailInputTest, NonFtnInputsDoNotMatch) {
  for (const auto* in : {"1@50", "rushfan@1", "frank@wwiv.net", "user@example.com",
                         "Frank Reid", "1", "1:13", "foo:bar/baz", "", "   ",
                         "123/45", "Bob @ 13/0", "1@", "someone@32765",
                         "Bob (foo)", "rushfan@wwiv.us @32767"}) {
    EXPECT_FALSE(parse_ftn_email_input(in).has_value()) << in;
  }
}

TEST(FtnEmailInputTest, FixupLeavesSimplifiedFtnAlone) {
  EXPECT_EQ("1:13/0@fidonet", fixup_user_entered_email("1:13/0@fidonet"));
  EXPECT_EQ("1:13/0", fixup_user_entered_email("1:13/0"));
  EXPECT_EQ("Michael Luko @ 1:13/0", fixup_user_entered_email("Michael Luko @ 1:13/0"));
  EXPECT_EQ("frank@wwiv.net @32767", fixup_user_entered_email("frank@wwiv.net"));
}

TEST(FtnEmailInputTest, ParenthesizedAddressWithDomain) {
  // Must not be turned into an Internet address (" @32767").
  EXPECT_EQ("Michael Luko (1:13/0@fidonet)",
            fixup_user_entered_email("Michael Luko (1:13/0@fidonet)"));
  EXPECT_EQ("(1:13/0@fidonet)", fixup_user_entered_email("(1:13/0@fidonet)"));
  EXPECT_EQ("Michael Luko (1:13/0@fidonet) ",
            fixup_user_entered_email("Michael Luko (1:13/0@fidonet) "));
  const auto r = parse_ftn_email_input("Michael Luko (1:13/0@fidonet)");
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ("Michael Luko", r->recipient_name);
  EXPECT_EQ("fidonet", r->address.domain());
  EXPECT_FALSE(r->legacy);

  // Parenthesized addresses without a domain keep the legacy suffix.
  EXPECT_EQ("rushfan (1:1/100) @32765", fixup_user_entered_email("rushfan (1:1/100)"));
}

TEST(FtnEmailInputTest, NegativeNodeRejected) {
  for (const auto* in : {"1:2/-1", "1:2/-1@fidonet", "Bob @ 1:2/-1", "Bob (1:2/-1)"}) {
    EXPECT_FALSE(parse_ftn_email_input(in).has_value()) << in;
  }
  EXPECT_TRUE(parse_ftn_email_input("1:2/0").has_value());
}

TEST(FtnEmailInputTest, LegacyAddressWithDomain) {
  // Must not be turned into an Internet address (" @32767").
  EXPECT_EQ("Michael Luko (1:13/0@fidonet) @32765",
            fixup_user_entered_email("Michael Luko (1:13/0@fidonet) @32765"));
  EXPECT_EQ("1:13/0@fidonet@32765", fixup_user_entered_email("1:13/0@fidonet@32765"));
  EXPECT_EQ("1:13/0@fidonet @32765", fixup_user_entered_email("1:13/0@fidonet @32765"));
  const auto r = parse_ftn_email_input("Michael Luko (1:13/0@fidonet) @32765");
  ASSERT_TRUE(r.has_value());
  EXPECT_TRUE(r->legacy);
  EXPECT_EQ("fidonet", r->address.domain());
  // Legacy syntax without a domain is unchanged.
  EXPECT_EQ("Michael Luko (1:13/0) @32765",
            fixup_user_entered_email("Michael Luko (1:13/0) @32765"));
}

TEST(FtnEmailInputTest, NegativePointAndEmptyDomainRejected) {
  for (const auto* in : {"1:2/3.-1", "1:2/3.-1@fidonet", "Bob @ 1:2/3.-1", "Bob (1:2/3.-1)",
                         "1:2/3@", "1:2/3.@", "Bob @ 1:2/3@", "Bob (1:2/3@)"}) {
    EXPECT_FALSE(parse_ftn_email_input(in).has_value()) << in;
  }
  EXPECT_TRUE(parse_ftn_email_input("1:2/3.1").has_value());
  EXPECT_TRUE(parse_ftn_email_input("1:2/3.0@fidonet").has_value());
}
