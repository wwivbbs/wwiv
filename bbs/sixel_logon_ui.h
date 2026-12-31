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
#ifndef INCLUDED_BBS_SIXEL_LOGON_UI_H
#define INCLUDED_BBS_SIXEL_LOGON_UI_H

#include "common/terminal_caps.h"
#include "sdk/config.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wwiv::bbs {

/** Color palette preset for the procedural minimalist Sixel logon UI. */
enum class SixelLogonTheme {
  slate,
  amber,
  green,
  midnight,
  retro,
};

struct RgbColor {
  uint8_t r{0};
  uint8_t g{0};
  uint8_t b{0};
};

struct SixelLogonPalette {
  const char* name{"slate"};
  RgbColor bg_top;
  RgbColor bg_bottom;
  RgbColor grid_line;
  RgbColor card_bg;
  RgbColor card_border;
  RgbColor header_left;
  RgbColor header_right;
  RgbColor accent;
  RgbColor title_fg;
  RgbColor subtitle_fg;
  RgbColor label_fg;
  RgbColor input_bg;
  RgbColor input_border;
  RgbColor input_focus_bg;
  RgbColor input_fg;
  RgbColor btn_primary_bg;
  RgbColor btn_primary_fg;
  RgbColor btn_secondary_bg;
  RgbColor btn_secondary_fg;
  RgbColor error_fg;
  RgbColor hint_fg;
};

/** 1-based terminal cell rectangle (matches ANSI CSI row;col H and SGR mouse). */
struct CellRect {
  int col{1};
  int row{1};
  int width{0};
  int height{1};

  [[nodiscard]] bool contains(int x, int y) const noexcept {
    return x >= col && x < col + width && y >= row && y < row + height;
  }
};

enum class LogonControlId {
  handle = 0,
  password = 1,
  sysop_password = 2,
  btn_logon = 3,
  btn_newuser = 4,
};

struct LogonCardLayout {
  CellRect card;
  CellRect header;
  CellRect handle_field;
  CellRect password_field;
  std::optional<CellRect> sysop_password_field;
  CellRect btn_logon;
  CellRect btn_newuser;
  CellRect status_line;
  CellRect hint_line;
  int handle_label_row{8};
  int password_label_row{11};
  int sysop_label_row{14};
  bool show_sysop_password{false};
};

enum class NewUserFieldId {
  handle,
  real_name,
  password,
  confirm_password,
  email,
  city_state,
  street,
  zipcode,
  country,
  voice_phone,
  data_phone,
  birthday,
  gender,
  callsign,
  computer_type,
};

struct NewUserFieldSpec {
  NewUserFieldId id{NewUserFieldId::handle};
  std::string label;
  bool required{false};
  bool masked{false};
  bool uppercase{false};
  int max_len{30};
};

struct NewUserFieldPlacement {
  NewUserFieldSpec spec;
  int label_row{7};
  CellRect rect;
};

enum class NewUserHitKind {
  none,
  field,
  btn_primary,
  btn_secondary,
};

struct NewUserHitResult {
  NewUserHitKind kind{NewUserHitKind::none};
  int field_index{-1};
};

struct NewUserPageLayout {
  CellRect card;
  CellRect header;
  std::vector<NewUserFieldPlacement> fields;
  CellRect btn_primary;
  CellRect btn_secondary;
  CellRect status_line;
  CellRect hint_line;
  int page_index{0};
  int total_pages{1};
};

struct NewUserValidationError {
  NewUserFieldId field{NewUserFieldId::handle};
  std::string message;
};

enum class SixelLogonResult {
  logged_in,
  hangup,
  fallback_to_stock,
};

/** Parses a wwiv.ini SIXEL_LOGON_THEME value (case-insensitive, defaults to slate). */
[[nodiscard]] SixelLogonTheme ParseSixelLogonTheme(std::string_view name);

/** Returns the color palette for theme. */
[[nodiscard]] const SixelLogonPalette& GetSixelLogonPalette(SixelLogonTheme theme);

/** Builds the 80x24 cell layout for the Log On card. */
[[nodiscard]] LogonCardLayout BuildLogonCardLayout(bool show_sysop_password);

/** Hit-tests 1-based terminal cell coordinates (x, y) against a Log On card layout. */
[[nodiscard]] std::optional<LogonControlId> HitTestLogonCard(const LogonCardLayout& layout,
                                                             int col, int row);

/**
 * Builds the dynamic list of New User fields from wwivconfig's newuser_config_t:
 * always includes Handle*, Password*, Confirm Password*, plus every Required or
 * Optional field (skipping Unused).
 */
[[nodiscard]] std::vector<NewUserFieldSpec> BuildNewUserFields(
    const wwiv::sdk::newuser_config_t& nc, int max_password_len = 8);

/** Splits fields into pages of at most 6 fields each (2 columns x 3 rows). */
[[nodiscard]] std::vector<NewUserPageLayout> PaginateNewUserFields(
    const std::vector<NewUserFieldSpec>& fields);

/** Hit-tests 1-based terminal cell coordinates (x, y) against a New User page layout. */
[[nodiscard]] NewUserHitResult HitTestNewUserPage(const NewUserPageLayout& layout,
                                                  int col, int row);

/** Footer hint shown on the Log On card. */
[[nodiscard]] std::string_view LogonCardFooterText() noexcept;

/** Footer hint shown on a New User registration page. */
[[nodiscard]] std::string_view NewUserCardFooterText() noexcept;

/** Status prompt shown when the System Password (SY) field is revealed. */
[[nodiscard]] std::string_view SysopPasswordPromptText() noexcept;

/**
 * Faint in-box placeholder for a format-sensitive New User field, or an empty
 * string when the field needs no hint. Real Name uses "First and last name"
 * when wwivconfig requires both names.
 */
[[nodiscard]] std::string NewUserFieldPlaceholder(NewUserFieldId id,
                                                 const wwiv::sdk::newuser_config_t& nc,
                                                 int min_password_len);

/** Placeholder to draw: empty once the field contains any text. */
[[nodiscard]] std::string VisibleNewUserPlaceholder(NewUserFieldId id,
                                                   std::string_view value,
                                                   const wwiv::sdk::newuser_config_t& nc,
                                                   int min_password_len);

/**
 * 1-based terminal column of the text cursor in an input field holding value.
 * Text starts one column in from the field's left edge.
 */
[[nodiscard]] int InputFieldCursorColumn(const CellRect& field, std::string_view value) noexcept;

/**
 * Validates collected New User field values against the specs and config rules.
 * Returns std::nullopt when valid, or the first offending field and message.
 */
[[nodiscard]] std::optional<NewUserValidationError> ValidateNewUserFields(
    const std::vector<NewUserFieldSpec>& specs,
    const std::vector<std::string>& values,
    const wwiv::sdk::newuser_config_t& nc,
    int min_password_len = 3,
    int max_password_len = 8);

/** Where the WWIV logo goes above the Log On card, if it fits. */
struct SixelLogonLogoPlan {
  bool show{false};
  // Whole rows to move the Log On card down to make room for the logo.
  int row_shift{0};
};

/**
 * Decides whether the classic WWIV logo fits above the Log On card.
 *
 * The logo is drawn at 2x or 1x when that fits, otherwise it is scaled down to
 * the space above the card. When the two rows above the card are not enough,
 * the card is moved down by whole rows into the unused rows below it. If the
 * logo would have to shrink below half size, or the card would pass row 24,
 * the logo is not shown and the card stays where it is.
 */
[[nodiscard]] SixelLogonLogoPlan PlanSixelLogonLogo(const LogonCardLayout& layout,
                                                   int cell_width_px = 10,
                                                   int cell_height_px = 20,
                                                   int canvas_width_px = 0,
                                                   int canvas_height_px = 0);

/** Moves every row of a Log On card layout down by row_shift rows. */
void OffsetLogonCardLayout(LogonCardLayout& layout, int row_shift);

/**
 * Generates (or retrieves from the in-memory cache) the 80x24 minimalist Sixel
 * background image for the Log On card. When show_logo is true, the classic
 * WWIV logo is drawn centered above layout.card, if it fits there. Move the
 * card down first with PlanSixelLogonLogo() and OffsetLogonCardLayout().
 */
[[nodiscard]] std::string RenderLogonCardSixel(SixelLogonTheme theme,
                                               std::string_view system_name,
                                               std::string_view subtitle,
                                               const LogonCardLayout& layout,
                                               int cell_width_px = 10,
                                               int cell_height_px = 20,
                                               int canvas_width_px = 0,
                                               int canvas_height_px = 0,
                                               bool show_logo = false);

/**
 * Generates (or retrieves from the in-memory cache) the 80x24 minimalist Sixel
 * background image for a New User registration page.
 */
[[nodiscard]] std::string RenderNewUserCardSixel(SixelLogonTheme theme,
                                                 std::string_view system_name,
                                                 std::string_view subtitle,
                                                 const NewUserPageLayout& layout,
                                                 int cell_width_px = 10,
                                                 int cell_height_px = 20,
                                                 int canvas_width_px = 0,
                                                 int canvas_height_px = 0);

/**
 * Chooses the character cell size, in pixels, used to draw the Sixel Log On
 * and New User cards so that the boxes line up with the ANSI text placed in
 * them. Uses the cell size the terminal reported (CSI 16 t, or its text area
 * pixel size divided by its rows and columns). If none is known, SyncTERM
 * (CTerm) gets its VGA 8x16 cell and other terminals get 10x20.
 */
[[nodiscard]] wwiv::common::CellSize ResolveSixelLogonCellSize(
    const wwiv::common::TerminalCaps& caps);

/** Pixel size of the 80x24 Sixel card image. */
struct SixelCanvasSize {
  int width{0};
  int height{0};
};

/**
 * Chooses the pixel size of the 80x24 Sixel card. When the terminal reported
 * its text area in pixels and the text grid is known, the card is sized from
 * those pixels (80 / columns by 24 / rows), which keeps fractional cell sizes.
 * Otherwise it is 80 by 24 times ResolveSixelLogonCellSize().
 */
[[nodiscard]] SixelCanvasSize ResolveSixelLogonCanvas(
    const wwiv::common::TerminalCaps& caps);

/** Clears the in-memory rendered Sixel card cache (primarily for tests). */
void ClearSixelLogonCardCache();

/** Returns the current number of cached Sixel cards (primarily for tests). */
[[nodiscard]] size_t SixelLogonCardCacheSize();

/**
 * True when the current caller should receive the minimalist Sixel Log On UI:
 * Sixel detected on the terminal, remote/ANSI capable, and SIXEL_LOGON_UI enabled
 * in wwiv.ini (default Y).
 */
[[nodiscard]] bool ShouldUseSixelLogonUi();

/**
 * Runs the interactive Sixel Log On (and optional New User) card loop.
 * Non-Sixel callers never enter this function.
 */
[[nodiscard]] SixelLogonResult RunSixelLogonUi(int ansi_status);

} // namespace wwiv::bbs

#endif
