/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*                Copyright (C)2026, WWIV Software Services               */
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

#include "bbs/sixel_logon_logo.h"
#include "bbs/sixel_logon_ui.h"
#include "common/image_preview.h"
#include "common/terminal_caps.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace wwiv::bbs;
using namespace wwiv::common;
using namespace wwiv::sdk;

namespace {

newuser_config_t MakeAllUnusedConfig() {
  newuser_config_t nc{};
  nc.use_real_name = newuser_item_type_t::unused;
  nc.use_voice_phone = newuser_item_type_t::unused;
  nc.use_data_phone = newuser_item_type_t::unused;
  nc.use_address_street = newuser_item_type_t::unused;
  nc.use_address_city_state = newuser_item_type_t::unused;
  nc.use_address_zipcode = newuser_item_type_t::unused;
  nc.use_address_country = newuser_item_type_t::unused;
  nc.use_callsign = newuser_item_type_t::unused;
  nc.use_gender = newuser_item_type_t::unused;
  nc.use_birthday = newuser_item_type_t::unused;
  nc.use_computer_type = newuser_item_type_t::unused;
  nc.use_email_address = newuser_item_type_t::unused;
  nc.first_last_name_required = newuser_item_type_t::unused;
  return nc;
}

newuser_config_t MakeFranksSixFieldConfig() {
  auto nc = MakeAllUnusedConfig();
  nc.use_real_name = newuser_item_type_t::required;
  nc.use_email_address = newuser_item_type_t::required;
  nc.use_address_city_state = newuser_item_type_t::optional;
  nc.first_last_name_required = newuser_item_type_t::required;
  return nc;
}

} // namespace

TEST(SixelLogonUiTest, ThemeParsingAndPalettes) {
  EXPECT_EQ(ParseSixelLogonTheme("slate"), SixelLogonTheme::slate);
  EXPECT_EQ(ParseSixelLogonTheme("AMBER"), SixelLogonTheme::amber);
  EXPECT_EQ(ParseSixelLogonTheme(" Green "), SixelLogonTheme::green);
  EXPECT_EQ(ParseSixelLogonTheme("midnight"), SixelLogonTheme::midnight);
  EXPECT_EQ(ParseSixelLogonTheme("ReTrO"), SixelLogonTheme::retro);
  EXPECT_EQ(ParseSixelLogonTheme("unknown_theme"), SixelLogonTheme::slate);
  EXPECT_EQ(ParseSixelLogonTheme(""), SixelLogonTheme::slate);

  EXPECT_STREQ(GetSixelLogonPalette(SixelLogonTheme::slate).name, "slate");
  EXPECT_STREQ(GetSixelLogonPalette(SixelLogonTheme::amber).name, "amber");
  EXPECT_STREQ(GetSixelLogonPalette(SixelLogonTheme::green).name, "green");
  EXPECT_STREQ(GetSixelLogonPalette(SixelLogonTheme::midnight).name, "midnight");
  EXPECT_STREQ(GetSixelLogonPalette(SixelLogonTheme::retro).name, "retro");
}

TEST(SixelLogonUiTest, ProceduralLogonCardSixelAndCache) {
  ClearSixelLogonCardCache();
  EXPECT_EQ(SixelLogonCardCacheSize(), 0u);

  const auto layout = BuildLogonCardLayout(false);
  const auto sixel1 = RenderLogonCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS",
                                           "WWIV 5.9  -  Node 1", layout, 10, 20);
  ASSERT_FALSE(sixel1.empty());
  EXPECT_TRUE(ValidateSixelStream(sixel1));
  EXPECT_EQ(sixel1.substr(0, 2), "\x1bP");
  EXPECT_EQ(sixel1.substr(sixel1.size() - 2), "\x1b\\");
  EXPECT_EQ(SixelLogonCardCacheSize(), 1u);

  // Repeat call hits the cache cleanly.
  const auto sixel2 = RenderLogonCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS",
                                           "WWIV 5.9  -  Node 1", layout, 10, 20);
  EXPECT_EQ(sixel1, sixel2);
  EXPECT_EQ(SixelLogonCardCacheSize(), 1u);

  // Different theme or SY: reveal produces a distinct cached card.
  const auto sy_layout = BuildLogonCardLayout(true);
  const auto sixel_sy = RenderLogonCardSixel(SixelLogonTheme::amber, "Eagle's Dare BBS",
                                             "WWIV 5.9  -  Node 1", sy_layout, 10, 20);
  ASSERT_FALSE(sixel_sy.empty());
  EXPECT_TRUE(ValidateSixelStream(sixel_sy));
  EXPECT_NE(sixel1, sixel_sy);
  EXPECT_EQ(SixelLogonCardCacheSize(), 2u);
}

TEST(SixelLogonUiTest, ProceduralNewUserCardSixel) {
  ClearSixelLogonCardCache();
  const auto nc = MakeFranksSixFieldConfig();
  const auto fields = BuildNewUserFields(nc, 32);
  const auto pages = PaginateNewUserFields(fields);
  ASSERT_EQ(pages.size(), 1u);

  const auto sixel = RenderNewUserCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS",
                                            "New User Registration", pages[0], 10, 20);
  ASSERT_FALSE(sixel.empty());
  EXPECT_TRUE(ValidateSixelStream(sixel));
  EXPECT_EQ(SixelLogonCardCacheSize(), 1u);
}

TEST(SixelLogonUiTest, DynamicNewUserFieldsAndPagination) {
  // 1) All unused -> 3 core fields on 1 page.
  const auto unused_fields = BuildNewUserFields(MakeAllUnusedConfig(), 8);
  ASSERT_EQ(unused_fields.size(), 3u);
  EXPECT_EQ(unused_fields[0].id, NewUserFieldId::handle);
  EXPECT_EQ(unused_fields[1].id, NewUserFieldId::password);
  EXPECT_EQ(unused_fields[2].id, NewUserFieldId::confirm_password);
  const auto unused_pages = PaginateNewUserFields(unused_fields);
  EXPECT_EQ(unused_pages.size(), 1u);

  // 2) Frank's 6-field config -> 6 fields on 1 single page.
  const auto frank_fields = BuildNewUserFields(MakeFranksSixFieldConfig(), 32);
  ASSERT_EQ(frank_fields.size(), 6u);
  EXPECT_TRUE(frank_fields[0].required);  // handle
  EXPECT_TRUE(frank_fields[1].required);  // real_name
  EXPECT_TRUE(frank_fields[2].required);  // password
  EXPECT_TRUE(frank_fields[3].required);  // confirm_password
  EXPECT_TRUE(frank_fields[4].required);  // email
  EXPECT_FALSE(frank_fields[5].required); // city_state (optional)
  const auto frank_pages = PaginateNewUserFields(frank_fields);
  ASSERT_EQ(frank_pages.size(), 1u);
  EXPECT_EQ(frank_pages[0].fields.size(), 6u);

  // 3) 10-field config -> 2 pages (6 on page 1, 4 on page 2).
  auto ten_nc = MakeFranksSixFieldConfig();
  ten_nc.use_address_street = newuser_item_type_t::optional;
  ten_nc.use_address_zipcode = newuser_item_type_t::required;
  ten_nc.use_voice_phone = newuser_item_type_t::optional;
  ten_nc.use_birthday = newuser_item_type_t::required;
  const auto ten_fields = BuildNewUserFields(ten_nc, 16);
  ASSERT_EQ(ten_fields.size(), 10u);
  const auto ten_pages = PaginateNewUserFields(ten_fields);
  ASSERT_EQ(ten_pages.size(), 2u);
  EXPECT_EQ(ten_pages[0].fields.size(), 6u);
  EXPECT_EQ(ten_pages[0].page_index, 0);
  EXPECT_EQ(ten_pages[0].total_pages, 2);
  EXPECT_EQ(ten_pages[1].fields.size(), 4u);
  EXPECT_EQ(ten_pages[1].page_index, 1);
  EXPECT_EQ(ten_pages[1].total_pages, 2);
}

TEST(SixelLogonUiTest, LogonCardHotspotHitTesting) {
  const auto layout = BuildLogonCardLayout(false);
  EXPECT_EQ(HitTestLogonCard(layout, layout.handle_field.col, layout.handle_field.row),
            LogonControlId::handle);
  EXPECT_EQ(HitTestLogonCard(layout, layout.password_field.col + 5, layout.password_field.row),
            LogonControlId::password);
  EXPECT_EQ(HitTestLogonCard(layout, layout.btn_logon.col + 2, layout.btn_logon.row),
            LogonControlId::btn_logon);
  EXPECT_EQ(HitTestLogonCard(layout, layout.btn_newuser.col + 2, layout.btn_newuser.row),
            LogonControlId::btn_newuser);
  EXPECT_EQ(HitTestLogonCard(layout, 1, 1), std::nullopt);

  const auto sy_layout = BuildLogonCardLayout(true);
  ASSERT_TRUE(sy_layout.sysop_password_field.has_value());
  EXPECT_EQ(HitTestLogonCard(sy_layout, sy_layout.sysop_password_field->col + 1,
                             sy_layout.sysop_password_field->row),
            LogonControlId::sysop_password);
}

TEST(SixelLogonUiTest, NewUserPageHotspotHitTesting) {
  const auto fields = BuildNewUserFields(MakeFranksSixFieldConfig(), 16);
  const auto pages = PaginateNewUserFields(fields);
  ASSERT_EQ(pages.size(), 1u);
  const auto& p = pages[0];

  const auto hit_f0 = HitTestNewUserPage(p, p.fields[0].rect.col + 2, p.fields[0].rect.row);
  EXPECT_EQ(hit_f0.kind, NewUserHitKind::field);
  EXPECT_EQ(hit_f0.field_index, 0);

  const auto hit_f5 = HitTestNewUserPage(p, p.fields[5].rect.col + 2, p.fields[5].rect.row);
  EXPECT_EQ(hit_f5.kind, NewUserHitKind::field);
  EXPECT_EQ(hit_f5.field_index, 5);

  const auto hit_pri = HitTestNewUserPage(p, p.btn_primary.col + 3, p.btn_primary.row);
  EXPECT_EQ(hit_pri.kind, NewUserHitKind::btn_primary);

  const auto hit_sec = HitTestNewUserPage(p, p.btn_secondary.col + 3, p.btn_secondary.row);
  EXPECT_EQ(hit_sec.kind, NewUserHitKind::btn_secondary);

  const auto hit_none = HitTestNewUserPage(p, 1, 1);
  EXPECT_EQ(hit_none.kind, NewUserHitKind::none);
}

TEST(SixelLogonUiTest, InlineFieldValidation) {
  const auto nc = MakeFranksSixFieldConfig();
  const auto specs = BuildNewUserFields(nc, 16);

  // Valid submission (optional city_state left blank).
  std::vector<std::string> vals = {"FRANK", "Frank Reid", "secret12", "secret12",
                                   "frank@wwiv.net", ""};
  EXPECT_EQ(ValidateNewUserFields(specs, vals, nc, 3, 16), std::nullopt);

  // Missing required handle.
  vals[0] = "   ";
  auto err = ValidateNewUserFields(specs, vals, nc, 3, 16);
  ASSERT_TRUE(err.has_value());
  EXPECT_EQ(err->field, NewUserFieldId::handle);
  vals[0] = "FRANK";

  // Real name missing last name when first_last_name_required is required.
  vals[1] = "Frank";
  err = ValidateNewUserFields(specs, vals, nc, 3, 16);
  ASSERT_TRUE(err.has_value());
  EXPECT_EQ(err->field, NewUserFieldId::real_name);
  vals[1] = "Frank Reid";

  // Password too short.
  vals[2] = "ab";
  vals[3] = "ab";
  err = ValidateNewUserFields(specs, vals, nc, 3, 16);
  ASSERT_TRUE(err.has_value());
  EXPECT_EQ(err->field, NewUserFieldId::password);
  vals[2] = "secret12";

  // Password confirmation mismatch.
  vals[3] = "different";
  err = ValidateNewUserFields(specs, vals, nc, 3, 16);
  ASSERT_TRUE(err.has_value());
  EXPECT_EQ(err->field, NewUserFieldId::confirm_password);
  vals[3] = "secret12";

  // Invalid email format.
  vals[4] = "not-an-email";
  err = ValidateNewUserFields(specs, vals, nc, 3, 16);
  ASSERT_TRUE(err.has_value());
  EXPECT_EQ(err->field, NewUserFieldId::email);
}

TEST(SixelLogonUiTest, HandleLabelIsRequired) {
  const auto fields = BuildNewUserFields(MakeFranksSixFieldConfig(), 16);
  ASSERT_FALSE(fields.empty());
  EXPECT_EQ(fields[0].id, NewUserFieldId::handle);
  EXPECT_EQ(fields[0].label, "Handle / Alias");
  EXPECT_TRUE(fields[0].required);
}

TEST(SixelLogonUiTest, FooterAndSysopPromptFitInsideCard) {
  const auto layout = BuildLogonCardLayout(false);
  const auto sy_layout = BuildLogonCardLayout(true);
  // Leave at least one column of padding on each side of the centered text,
  // and keep the text rectangle inside the card border.
  EXPECT_LE(static_cast<int>(LogonCardFooterText().size()) + 2, layout.hint_line.width);
  EXPECT_GE(layout.hint_line.col, layout.card.col + 1);
  EXPECT_LE(layout.hint_line.col + layout.hint_line.width,
            layout.card.col + layout.card.width - 1);

  EXPECT_LE(static_cast<int>(SysopPasswordPromptText().size()) + 2, sy_layout.status_line.width);
  EXPECT_GE(sy_layout.status_line.col, sy_layout.card.col + 1);
  EXPECT_LE(sy_layout.status_line.col + sy_layout.status_line.width,
            sy_layout.card.col + sy_layout.card.width - 1);
  EXPECT_LE(static_cast<int>(std::string("Unknown user. Check your handle or click New User.").size()) + 2,
            layout.status_line.width);

  const auto pages = PaginateNewUserFields(BuildNewUserFields(MakeFranksSixFieldConfig(), 16));
  ASSERT_EQ(pages.size(), 1u);
  EXPECT_LE(static_cast<int>(NewUserCardFooterText().size()) + 2, pages[0].hint_line.width);
  EXPECT_GE(pages[0].hint_line.col, pages[0].card.col + 1);
  EXPECT_LE(pages[0].hint_line.col + pages[0].hint_line.width,
            pages[0].card.col + pages[0].card.width - 1);
}

TEST(SixelLogonUiTest, FormatPlaceholdersAndCursorColumn) {
  auto nc = MakeFranksSixFieldConfig();
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::real_name, nc, 4), "First and last name");
  nc.first_last_name_required = newuser_item_type_t::optional;
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::real_name, nc, 4), "Your real name");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::password, nc, 4), "At least 4 characters");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::password, nc, 3), "At least 3 characters");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::email, nc, 4), "you@example.com");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::city_state, nc, 4), "e.g. Springfield, VA");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::birthday, nc, 4), "MM/DD/YY");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::voice_phone, nc, 4), "XXX-XXX-XXXX");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::data_phone, nc, 4), "XXX-XXX-XXXX");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::zipcode, nc, 4), "12345");
  EXPECT_EQ(NewUserFieldPlaceholder(NewUserFieldId::callsign, nc, 4), "e.g. W1AW");
  EXPECT_TRUE(NewUserFieldPlaceholder(NewUserFieldId::handle, nc, 4).empty());

  EXPECT_EQ(VisibleNewUserPlaceholder(NewUserFieldId::email, "", nc, 4), "you@example.com");
  EXPECT_TRUE(VisibleNewUserPlaceholder(NewUserFieldId::email, "f", nc, 4).empty());

  const auto layout = BuildLogonCardLayout(false);
  const auto& field = layout.handle_field;
  EXPECT_EQ(InputFieldCursorColumn(field, ""), field.col + 1);
  EXPECT_EQ(InputFieldCursorColumn(field, "FRANK"), field.col + 1 + 5);
  EXPECT_EQ(InputFieldCursorColumn(field, "FRANK "), field.col + 1 + 6);
  EXPECT_EQ(InputFieldCursorColumn(field, std::string(80, 'X')), field.col + 1 + (field.width - 2));
}

TEST(SixelLogonUiTest, ResolveCellSizeUsesReportedSize) {
  TerminalCaps caps;
  caps.cell_width_px = 9;
  caps.cell_height_px = 19;
  caps.cterm_version = 1326;
  const auto cell = ResolveSixelLogonCellSize(caps);
  EXPECT_EQ(9, cell.width);
  EXPECT_EQ(19, cell.height);

  // 8x8 fonts (SyncTERM 80x43 and 80x50) are kept, not replaced.
  caps.cell_width_px = 8;
  caps.cell_height_px = 8;
  const auto ega = ResolveSixelLogonCellSize(caps);
  EXPECT_EQ(8, ega.width);
  EXPECT_EQ(8, ega.height);
}

TEST(SixelLogonUiTest, ResolveCellSizeSyncTermFallbackIs8x16) {
  TerminalCaps caps;
  caps.sixel = true;
  caps.cterm_version = 1326;
  const auto cell = ResolveSixelLogonCellSize(caps);
  EXPECT_EQ(8, cell.width);
  EXPECT_EQ(16, cell.height);
}

TEST(SixelLogonUiTest, ResolveCellSizeOtherTerminalFallbackIs10x20) {
  TerminalCaps caps;
  caps.sixel = true;
  const auto cell = ResolveSixelLogonCellSize(caps);
  EXPECT_EQ(10, cell.width);
  EXPECT_EQ(20, cell.height);

  // Implausible reported sizes fall back too.
  caps.cell_width_px = 200;
  caps.cell_height_px = 3;
  const auto bad = ResolveSixelLogonCellSize(caps);
  EXPECT_EQ(10, bad.width);
  EXPECT_EQ(20, bad.height);
}

TEST(SixelLogonUiTest, SyncTermCellSizeRendersOneCellPerCharacter) {
  // At 8x16 the 80x24 card is 640x384 pixels, which fits SyncTERM's
  // 640x384 text area (80x24 with the status line) without scrolling.
  ClearSixelLogonCardCache();
  const auto layout = BuildLogonCardLayout(false);
  const auto sixel = RenderLogonCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS",
                                          "WWIV 5.10  -  Node 1", layout, 8, 16);
  const auto size = SixelRasterSize(sixel);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(640, size->width);
  EXPECT_EQ(384, size->height);
}

TEST(SixelLogonUiTest, CanvasUsesTextAreaPixelsForFractionalCells) {
  // xterm.js may report a rounded CSI 16 t cell while the text area is
  // 768x432 CSS pixels for 80x24, a 9.6x18 cell. The card must be 768x432.
  TerminalCaps caps;
  caps.sixel = true;
  caps.cell_width_px = 10;
  caps.cell_height_px = 18;
  caps.text_area_width_px = 768;
  caps.text_area_height_px = 432;
  caps.screen_cols = 80;
  caps.screen_rows = 24;
  const auto canvas = ResolveSixelLogonCanvas(caps);
  EXPECT_EQ(768, canvas.width);
  EXPECT_EQ(432, canvas.height);

  ClearSixelLogonCardCache();
  const auto layout = BuildLogonCardLayout(false);
  const auto sixel = RenderLogonCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS",
                                          "WWIV 5.10  -  Node 1", layout, 10, 18,
                                          canvas.width, canvas.height);
  const auto size = SixelRasterSize(sixel);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(768, size->width);
  EXPECT_EQ(432, size->height);
}

TEST(SixelLogonUiTest, CanvasFallsBackToCellSizeWithoutTextArea) {
  TerminalCaps caps;
  caps.sixel = true;
  caps.cterm_version = 1326;
  const auto canvas = ResolveSixelLogonCanvas(caps);
  EXPECT_EQ(640, canvas.width);
  EXPECT_EQ(384, canvas.height);
}

TEST(SixelLogonUiTest, SyncTerm80x25With24RowsUses8x16And640x384) {
  // SyncTERM 80x25 reports 640x400. If the grid is 24 rows, 400/24 is not a
  // whole cell, so the card must stay 8x16 and 640x384, not 8x17 or 640x400.
  TerminalCaps caps;
  caps.sixel = true;
  caps.cterm_version = 1326;
  caps.cell_width_px = 8;
  caps.cell_height_px = 17;
  caps.text_area_width_px = 640;
  caps.text_area_height_px = 400;
  caps.screen_cols = 80;
  caps.screen_rows = 24;
  const auto cell = ResolveSixelLogonCellSize(caps);
  EXPECT_EQ(8, cell.width);
  EXPECT_EQ(16, cell.height);
  const auto canvas = ResolveSixelLogonCanvas(caps);
  EXPECT_EQ(640, canvas.width);
  EXPECT_EQ(384, canvas.height);

  // The same text area with the matching 25-row grid is 8x16, and the 24-row
  // card is still 384 px tall.
  caps.cell_height_px = 16;
  caps.screen_rows = 25;
  const auto matched = ResolveSixelLogonCanvas(caps);
  EXPECT_EQ(640, matched.width);
  EXPECT_EQ(384, matched.height);
}

TEST(SixelLogonUiTest, SyncTerm19And20Report25RowsOr24Rows) {
  for (const int version : {1326, 2000}) {
    SCOPED_TRACE(version);
    TerminalCaps caps;
    caps.sixel = true;
    caps.cterm_version = version;
    caps.screen_cols = 80;
    caps.screen_rows = 24;
    caps.text_area_width_px = 640;
    caps.text_area_height_px = 400;
    caps.cell_width_px = 8;
    caps.cell_height_px = 17;
    EXPECT_TRUE(CTermTextAreaMismatch(version, 640, 400, 80, 24));
    auto cell = ResolveSixelLogonCellSize(caps);
    EXPECT_EQ(8, cell.width);
    EXPECT_EQ(16, cell.height);
    auto canvas = ResolveSixelLogonCanvas(caps);
    EXPECT_EQ(640, canvas.width);
    EXPECT_EQ(384, canvas.height);

    caps.text_area_height_px = 384;
    caps.cell_width_px = 8;
    caps.cell_height_px = 16;
    EXPECT_FALSE(CTermTextAreaMismatch(version, 640, 384, 80, 24));
    cell = ResolveSixelLogonCellSize(caps);
    EXPECT_EQ(8, cell.width);
    EXPECT_EQ(16, cell.height);
    canvas = ResolveSixelLogonCanvas(caps);
    EXPECT_EQ(640, canvas.width);
    EXPECT_EQ(384, canvas.height);
  }
}

TEST(SixelLogonUiTest, CTermBrowserFractionalTextAreaKeepsExactCanvas) {
  // The web terminal can answer as CTerm 2.0 while xterm.js still reports
  // fractional cells. Its canvas must match the same terminal without CTerm.
  struct Case {
    double cell_w;
    double cell_h;
    int rows;
  };
  const Case cases[] = {
      {10.6, 19.2, 24}, {10.6, 19.2, 25}, {9.6, 18.0, 24}, {9.6, 19.2, 25}, {10.0, 19.2, 24},
      // Whole-pixel columns, and 450 px tall divides by 25 rows (18 px).
      {10.0, 18.75, 24},
  };
  for (const auto& c : cases) {
    SCOPED_TRACE(c.cell_w);
    SCOPED_TRACE(c.cell_h);
    SCOPED_TRACE(c.rows);
    TerminalCaps caps;
    caps.sixel = true;
    caps.cterm_version = 2000;
    caps.cell_width_px = static_cast<int>(std::lround(c.cell_w));
    caps.cell_height_px = static_cast<int>(std::lround(c.cell_h));
    caps.text_area_width_px = static_cast<int>(std::lround(80 * c.cell_w));
    caps.text_area_height_px = static_cast<int>(std::lround(c.rows * c.cell_h));
    caps.screen_cols = 80;
    caps.screen_rows = c.rows;
    EXPECT_FALSE(CTermTextAreaMismatch(caps.cterm_version, caps.text_area_width_px,
                                       caps.text_area_height_px, 80, c.rows));
    const auto cell = ResolveSixelLogonCellSize(caps);
    EXPECT_EQ(caps.cell_width_px, cell.width);
    EXPECT_EQ(caps.cell_height_px, cell.height);
    const auto canvas = ResolveSixelLogonCanvas(caps);
    EXPECT_EQ(caps.text_area_width_px, canvas.width);
    EXPECT_EQ(static_cast<int>(std::lround(24.0 * caps.text_area_height_px / c.rows)),
              canvas.height);

    caps.cterm_version = 0;
    const auto plain = ResolveSixelLogonCanvas(caps);
    EXPECT_EQ(plain.width, canvas.width);
    EXPECT_EQ(plain.height, canvas.height);
  }
}

TEST(SixelLogonUiTest, XtermJsFractionalTextAreaKeepsExactCanvas) {
  TerminalCaps caps;
  caps.sixel = true;
  caps.cterm_version = 0;
  caps.cell_width_px = 10;
  caps.cell_height_px = 20;
  caps.text_area_width_px = 792;
  caps.text_area_height_px = 474;
  caps.screen_cols = 80;
  caps.screen_rows = 24;
  const auto canvas = ResolveSixelLogonCanvas(caps);
  EXPECT_EQ(792, canvas.width);
  EXPECT_EQ(474, canvas.height);
}

TEST(SixelLogonUiTest, CardCacheStaysBounded) {
  ClearSixelLogonCardCache();
  const auto layout = BuildLogonCardLayout(false);
  for (int i = 0; i < 40; ++i) {
    const auto sixel =
        RenderLogonCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS", "WWIV 5.10  -  Node 1",
                             layout, 10, 20, 640 + i, 384);
    EXPECT_FALSE(sixel.empty());
  }
  EXPECT_LE(SixelLogonCardCacheSize(), 32u);
  ClearSixelLogonCardCache();
}

TEST(SixelLogonUiTest, EmbeddedLogoDecodes) {
  const auto& logo = GetSixelLogonLogo();
  EXPECT_EQ(270, logo.width);
  EXPECT_EQ(127, logo.height);
  const auto pixels = static_cast<size_t>(logo.width) * static_cast<size_t>(logo.height);
  EXPECT_EQ(pixels, logo.opaque.size());
  EXPECT_EQ(pixels * 3u, logo.rgb.size());
  // The corners were the black background, which is keyed out.
  ASSERT_EQ(pixels, logo.opaque.size());
  EXPECT_EQ(0, logo.opaque.front());
  EXPECT_EQ(0, logo.opaque.back());
  const auto opaque = std::count(logo.opaque.begin(), logo.opaque.end(), uint8_t{1});
  EXPECT_GT(opaque, 0);
  EXPECT_LT(static_cast<size_t>(opaque), pixels);
}

TEST(SixelLogonUiTest, LogoMovesLogonCardDownOn80x24) {
  const auto layout = BuildLogonCardLayout(false);
  for (const auto& cell : {CellSize{8, 16}, CellSize{10, 20}}) {
    const auto plan = PlanSixelLogonLogo(layout, cell.width, cell.height);
    EXPECT_TRUE(plan.show) << cell.width << "x" << cell.height;
    EXPECT_EQ(3, plan.row_shift) << cell.width << "x" << cell.height;
    auto moved = layout;
    OffsetLogonCardLayout(moved, plan.row_shift);
    EXPECT_EQ(layout.card.row + 3, moved.card.row);
    EXPECT_EQ(24, moved.card.row + moved.card.height - 1);
    EXPECT_EQ(layout.handle_field.row + 3, moved.handle_field.row);
    EXPECT_EQ(layout.password_field.row + 3, moved.password_field.row);
    EXPECT_EQ(layout.btn_logon.row + 3, moved.btn_logon.row);
    EXPECT_EQ(layout.hint_line.row + 3, moved.hint_line.row);
    EXPECT_EQ(layout.handle_label_row + 3, moved.handle_label_row);
    EXPECT_EQ(layout.card.col, moved.card.col);
    EXPECT_EQ(layout.handle_field.col, moved.handle_field.col);
  }
}

TEST(SixelLogonUiTest, LogoKeepsBothLogonCardsWithin24Rows) {
  // The card is a fixed {14, 3, 54, 19} with or without the System Password
  // field. That field fits inside the card, and the other controls move only
  // within it, so shifting the card for the logo stays on the 24-row screen.
  for (const bool show_sysop_password : {false, true}) {
    for (const auto& cell : {CellSize{8, 16}, CellSize{10, 20}}) {
      SCOPED_TRACE(show_sysop_password);
      SCOPED_TRACE(cell.width);
      auto layout = BuildLogonCardLayout(show_sysop_password);
      EXPECT_EQ(14, layout.card.col);
      EXPECT_EQ(3, layout.card.row);
      EXPECT_EQ(54, layout.card.width);
      EXPECT_EQ(19, layout.card.height);
      const auto plan = PlanSixelLogonLogo(layout, cell.width, cell.height);
      EXPECT_TRUE(plan.show);
      EXPECT_EQ(3, plan.row_shift);
      OffsetLogonCardLayout(layout, plan.row_shift);
      EXPECT_LE(layout.card.row + layout.card.height - 1, 24);
      EXPECT_LE(layout.status_line.row, 24);
      EXPECT_LE(layout.hint_line.row, 24);
      EXPECT_LE(layout.btn_logon.row, 24);
      EXPECT_LE(layout.btn_newuser.row, 24);
      EXPECT_EQ(show_sysop_password, layout.sysop_password_field.has_value());
      if (layout.sysop_password_field.has_value()) {
        EXPECT_LE(layout.sysop_password_field->row, 24);
      }
    }
  }
}

TEST(SixelLogonUiTest, LogoKeepsCardAlignmentWhenShifted) {
  // Shifting by whole rows must not change the card's columns, so the ANSI
  // text stays inside the Sixel wells.
  auto layout = BuildLogonCardLayout(true);
  const auto before = layout;
  OffsetLogonCardLayout(layout, 3);
  EXPECT_EQ(before.header.row + 3, layout.header.row);
  ASSERT_TRUE(layout.sysop_password_field.has_value());
  EXPECT_EQ(before.sysop_password_field->row + 3, layout.sysop_password_field->row);
  EXPECT_EQ(before.sysop_label_row + 3, layout.sysop_label_row);
  EXPECT_EQ(before.btn_newuser.col, layout.btn_newuser.col);
  EXPECT_EQ(before.status_line.width, layout.status_line.width);

  auto same = BuildLogonCardLayout(false);
  const auto unchanged = same;
  OffsetLogonCardLayout(same, 0);
  EXPECT_EQ(unchanged.card.row, same.card.row);
  EXPECT_EQ(unchanged.hint_line.row, same.hint_line.row);
}

TEST(SixelLogonUiTest, LogoChangesRenderedCardAndKeepsCanvasSize) {
  ClearSixelLogonCardCache();
  auto layout = BuildLogonCardLayout(false);
  const auto plain = RenderLogonCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS",
                                          "WWIV 5.10  -  Node 1", layout, 8, 16);
  const auto plan = PlanSixelLogonLogo(layout, 8, 16);
  ASSERT_TRUE(plan.show);
  OffsetLogonCardLayout(layout, plan.row_shift);
  const auto with_logo = RenderLogonCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS",
                                              "WWIV 5.10  -  Node 1", layout, 8, 16, 0, 0, true);
  EXPECT_NE(plain, with_logo);
  const auto size = SixelRasterSize(with_logo);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(640, size->width);
  EXPECT_EQ(384, size->height);
  // Rendering again without the logo still returns the plain card.
  const auto plain_again = RenderLogonCardSixel(SixelLogonTheme::slate, "Eagle's Dare BBS",
                                                "WWIV 5.10  -  Node 1", BuildLogonCardLayout(false),
                                                8, 16);
  EXPECT_EQ(plain, plain_again);
  ClearSixelLogonCardCache();
}
