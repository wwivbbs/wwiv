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
/*                                                                        */
/**************************************************************************/
#include "common/printfile.h"

#include "common/input.h"
#include "common/menus/menu_data_util.h"
#include "common/terminal_caps.h"
#include "core/file.h"
#include "core/os.h"
#include "core/scope_exit.h"
#include "core/stl.h"
#include "core/strings.h"
#include "core/textfile.h"
#include "local_io/keycodes.h"
#include "local_io/local_io.h"
#include "sdk/config.h"
#include <algorithm>
#include <cstring>
#include <chrono>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace wwiv::common {

using namespace std::chrono;
using namespace std::chrono_literals;
using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;

namespace {

bool is_number(const std::string& s) {
  // Limit the length so to_number can't overflow.
  return !s.empty() && s.size() <= 6 &&
         std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// Parses "c<cols>" or "c<cols>x<lines>".
bool parse_size(const std::string& s, int& cols, int& lines) {
  if (s.size() < 2 || (s.front() != 'c' && s.front() != 'C')) {
    return false;
  }
  const auto rest = s.substr(1);
  const auto x = rest.find_first_of("xX");
  const auto c = rest.substr(0, x);
  if (!is_number(c)) {
    return false;
  }
  cols = to_number<int>(c);
  lines = 0;
  if (x == std::string::npos) {
    return true;
  }
  const auto l = rest.substr(x + 1);
  if (!is_number(l)) {
    return false;
  }
  lines = to_number<int>(l);
  return true;
}

std::vector<std::string> split_dots(const std::string& s) {
  std::vector<std::string> parts;
  std::string::size_type start = 0;
  for (auto pos = s.find('.'); pos != std::string::npos; pos = s.find('.', start)) {
    parts.push_back(s.substr(start, pos - start));
    start = pos + 1;
  }
  parts.push_back(s.substr(start));
  return parts;
}

// Display file extensions, best first, that the caller can display.
std::vector<std::string> display_file_types(const display_file_request_t& r) {
  if (r.sixel && r.ansi && r.color) {
    return {"six", "ans", "b&w", "msg"};
  }
  if (r.ansi && r.color) {
    return {"ans", "b&w", "msg"};
  }
  if (r.ansi) {
    return {"b&w", "msg"};
  }
  return {"msg"};
}

struct display_file_candidate_t {
  std::filesystem::path path;
  display_file_name_t name;
};

// Picks the size class, then a random version within it.
std::filesystem::path choose_display_file(std::vector<display_file_candidate_t> candidates,
                                          const display_file_request_t& r,
                                          const random_number_fn& random) {
  using size_class = std::pair<int, int>;
  std::optional<size_class> best_fit;
  std::optional<size_class> smallest;
  for (const auto& c : candidates) {
    const size_class sc{c.name.cols, c.name.lines};
    if (c.name.cols <= r.cols && c.name.lines <= r.lines && (!best_fit || sc > *best_fit)) {
      best_fit = sc;
    }
    if (!smallest || sc < *smallest) {
      smallest = sc;
    }
  }
  const auto chosen = best_fit.value_or(*smallest);
  std::erase_if(candidates, [&](const display_file_candidate_t& c) {
    return size_class{c.name.cols, c.name.lines} != chosen;
  });
  // Sort so the same random number always picks the same file.
  std::ranges::sort(candidates, [](const auto& a, const auto& b) {
    return std::tie(a.name.version, a.path) < std::tie(b.name.version, b.path);
  });
  const auto max_index = static_cast<int>(candidates.size()) - 1;
  const auto index = max_index > 0 ? std::clamp(random(max_index), 0, max_index) : 0;
  return candidates.at(index).path;
}

} // namespace

std::optional<display_file_name_t> ParseDisplayFileName(const std::string& base,
                                                        const std::string& filename,
                                                        bool bare_number_is_width) {
#if defined(_WIN32) || defined(__OS2__)
  // Case-insensitive file systems.
  const auto b = ToStringLowerCase(base);
  const auto fn = ToStringLowerCase(filename);
#else
  const auto& b = base;
  const auto& fn = filename;
#endif
  if (b.empty() || fn.size() <= b.size() + 1 || !fn.starts_with(b) || fn[b.size()] != '.') {
    return std::nullopt;
  }
  auto parts = split_dots(fn.substr(b.size() + 1));
  display_file_name_t n{};
  n.ext = parts.back();
  parts.pop_back();
  if (n.ext != "six" && n.ext != "ans" && n.ext != "b&w" && n.ext != "msg") {
    return std::nullopt;
  }
  switch (parts.size()) {
  case 0:
    return n;
  case 1:
    if (is_number(parts[0])) {
      if (bare_number_is_width) {
        n.cols = to_number<int>(parts[0]);
        n.bare_width = true;
      } else {
        n.version = to_number<int>(parts[0]);
      }
      return n;
    }
    if (parse_size(parts[0], n.cols, n.lines)) {
      return n;
    }
    return std::nullopt;
  case 2:
    // <n>.c<cols>[x<lines>] is unambiguous, so it's read the same way either way.
    if (is_number(parts[0]) && parse_size(parts[1], n.cols, n.lines)) {
      n.version = to_number<int>(parts[0]);
      return n;
    }
    return std::nullopt;
  default:
    return std::nullopt;
  }
}

std::filesystem::path ResolveDisplayFile(const std::vector<std::filesystem::path>& dirs,
                                         const std::string& basename,
                                         const display_file_request_t& request,
                                         const random_number_fn& random) {
  const auto has_extension = basename.find('.') != std::string::npos;
  const auto types = display_file_types(request);
  for (const auto& dir : dirs) {
    const auto file = FilePath(dir, basename);
    if (has_extension) {
      // An explicit file name is shown as-is.
      if (File::Exists(file)) {
        return file;
      }
      continue;
    }

    // One directory scan finds every variant of every type.
    const auto base = file.filename().string();
    std::vector<display_file_candidate_t> found;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(file.parent_path(), ec), end; !ec && it != end;
         it.increment(ec)) {
      auto n =
          ParseDisplayFileName(base, it->path().filename().string(), request.bare_number_is_width);
      if (std::error_code fec; n && it->is_regular_file(fec)) {
        found.push_back({it->path(), std::move(n.value())});
      }
    }

    for (const auto& type : types) {
      std::vector<display_file_candidate_t> of_type;
      std::ranges::copy_if(found, std::back_inserter(of_type),
                           [&](const auto& c) { return c.name.ext == type; });
      // Before revision 7, a width variant was only used when the plain file existed.
      const auto has_plain = std::ranges::any_of(of_type, [](const auto& c) {
        return !c.name.bare_width && c.name.version == 0 && c.name.cols == 0 && c.name.lines == 0;
      });
      if (!has_plain) {
        std::erase_if(of_type, [](const auto& c) { return c.name.bare_width; });
      }
      if (!of_type.empty()) {
        return choose_display_file(std::move(of_type), request, random);
      }
    }
  }
  // Nothing matched, return the input.
  return basename;
}

std::filesystem::path CreateFullPathToPrint(const std::vector<std::filesystem::path>& dirs,
                                            const User& user, const Config& config,
                                            const std::string& basename, bool sixel) {
  display_file_request_t r{};
  r.ansi = user.ansi();
  r.color = user.color();
  r.sixel = sixel;
  r.cols = user.screen_width();
  r.lines = user.screen_lines();
  r.bare_number_is_width = config.config_revision_number() < kConfigRevisionDisplayFileVariants;
  return ResolveDisplayFile(dirs, basename, r, os::random_number);
}

class printfile_opts {
public:
  printfile_opts(SessionContext& sc, Output& out, const std::string& raw, bool abtable, bool forcep)
    : sess(sc), out_(out), abortable(abtable), force_pause(forcep) {
    menus::menu_data_and_options_t t(raw);
    data_ = t.data();
    saved_disable_pause = sess.disable_pause();
    saved_user_has_pause = out.user().pause();
    if (!t.opts_empty()) {
      for (const auto& [key, value] : t.opts()) {
        if (key == "pause") {
          if (value == "on") {
            sess.disable_pause(false);
            out.user().set_flag(User::pauseOnPage, true);
          } else if (value == "off") {
            sess.disable_pause(true);
            out.user().set_flag(User::pauseOnPage, false);
          } else if (value == "start") {
            bout.pausescr();
          } else if (value == "end") {
            pause_at_end = true;
          }
        } else if (key == "bps") {
          bps = to_number<int>(value);
          sess.set_file_bps(bps);
        }
      }
    }
  }
  ~printfile_opts() {
    sess.disable_pause(saved_disable_pause);
    out_.user().set_flag(User::pauseOnPage, saved_user_has_pause);
    if (pause_at_end) {
      bout.pausescr();
    }
  }

  [[nodiscard]] std::string data() const noexcept { return data_; }

private:
  std::string data_;
  SessionContext& sess;
  Output& out_;
public:
  bool abortable{true};
  bool force_pause{true};
  bool pause_at_start{false};
  bool pause_at_end{false};
  bool saved_disable_pause{false};
  bool saved_user_has_pause{false};
  int bps{0};
};


/**
 * Prints the file file_name.  Returns true if the file exists and is not
 * zero length.  Returns false if the file does not exist or is zero length
 *
 * @param file_path Full path to the file to display
 * @param abortable If true, a keyboard input may abort the display
 * @param force_pause Should pauses be used even for ANSI files - Normally
 *        pause on screen is disabled for ANSI files.
 *
 * @return true if the file exists and is not zero length
 */
// ReSharper disable once CppMemberFunctionMayBeConst
bool Output::printfile_path(const std::filesystem::path& file_path, bool abortable, bool force_pause) {
  auto at_exit = finally([this]() { sess().set_file_bps(0); });
  if (!File::Exists(file_path)) {
    // No need to print a file that does not exist.
    return false;
  }
  if (std::error_code ec; !is_regular_file(file_path, ec)) {
    // Not a file, no need to print a file that is not a file.
    return false;
  }
  if (iequals(file_path.extension().string(), ".six")) {
    // Sixel images are sent raw, never as text.
    return print_sixel(file_path, abortable);
  }

  const auto save_mci = bout.mci_enabled();
  auto at_exit_mci = finally([=]() { bout.set_mci_enabled(save_mci); });
  bout.enable_mci();
  TextFile tf(file_path, "rb");
  const auto v = tf.ReadFileIntoVector();

  const auto start_time = system_clock::now();
  auto num_written = 0;
  for (const auto& s : v) {
    num_written += bout.outstr(s);
    bout.nl();
    // If this is an ANSI file, then don't pause
    // (since we may be moving around
    // on the screen, unless the caller tells us to pause anyway)
    if (const auto has_ansi = contains(s, local::io::ESC); has_ansi && !force_pause) {
      bout.clear_lines_listed();
    }
    if (contains(s, local::io::CZ)) {
      // We are done here on a control-Z since that's DOS EOF.  Also ANSI
      // files created with PabloDraw expect that anything after a Control-Z
      // is fair game for metadata and includes SAUCE metadata after it which
      // we do not want to render in the bbs.
      break;
    }
    if (abortable && bin.checka()) {
      break;
    }
  }
  bout.flush();

  if (sess().bps() > 0) {
    const auto elapsed_ms = duration_cast<milliseconds>(system_clock::now() - start_time);
    const auto actual_cps = static_cast<long>(num_written) * 1000 / (elapsed_ms.count() + 1);
    VLOG(1) << "Record CPS for file: " << file_path.string() << "; CPS: " << actual_cps;
  }
  return !v.empty();
}

bool Output::printfile(const std::string& data, bool abortable, bool force_pause) {
  const printfile_opts opts(sess(), *this, data, abortable, force_pause);

  const std::vector<std::filesystem::path> dirs{sess().dirs().current_menu_gfiles_directory(), 
    sess().dirs().gfiles_directory()};

  auto full_path_name = CreateFullPathToPrint(dirs, context().u(), context().config(),
                                              opts.data(), sess().sixel_enabled());
  auto shown = printfile_path(full_path_name, abortable, force_pause);
  if (!shown && sess().sixel_enabled() &&
      iequals(full_path_name.extension().string(), ".six")) {
    // The .six file that was picked is empty, truncated, or invalid. Show the
    // file that would have been picked without Sixel, if there is one.
    const auto fallback = CreateFullPathToPrint(dirs, context().u(), context().config(),
                                                opts.data(), false);
    if (fallback != full_path_name && File::Exists(fallback)) {
      full_path_name = fallback;
      shown = printfile_path(full_path_name, abortable, force_pause);
    }
  }
  if (shown && iequals(full_path_name.extension().string(), ".six") && !opts.pause_at_end &&
      user().pause() && !sess().disable_pause() && !sess().hangup() && bin.nsp() != -1) {
    // Let the caller look at the image before the next text scrolls it away.
    // Skip it if this printfile has "pause=end", if pausing is off (the user's
    // setting, pause=off, or TempDisablePause), or if the caller hung up or
    // aborted. ShowImage and menus don't come through here, so they don't pause.
    pausescr();
    sess().sixel_pause_pending(true);
  }
  return shown;
}

// Like bin.checka(), but keys that don't abort (Enter, for example) are put
// back, so they still answer the pause that follows the image.
bool Output::SixelAbortRequested() {
  if (bin.nsp() == -1) {
    bout.clear_lines_listed();
    bin.clearnsp();
    return true;
  }
  std::string kept;
  auto aborted = false;
  while (bin.bkbhit() && !aborted && !sess().hangup()) {
    const auto ch = bin.bgetch();
    switch (ch) {
    case wwiv::local::io::CC:
    case wwiv::local::io::SPACE:
    case wwiv::local::io::CX:
    case 'Q':
    case 'q':
      bout.clear_lines_listed();
      aborted = true;
      break;
    case 'P':
    case 'p':
    case wwiv::local::io::CS:
      bout.clear_lines_listed();
      (void)bin.getkey();
      break;
    default:
      kept.push_back(ch);
      break;
    }
  }
  // Put the other keys back in front of anything already in the macro buffer.
  if (!kept.empty()) {
    std::string rest;
    if (bin.charbufferpointer_) {
      rest = &bin.charbuffer[bin.charbufferpointer_];
    }
    kept += rest;
    if (kept.size() < sizeof(bin.charbuffer) - 1) {
std::memcpy(bin.charbuffer + 1, kept.c_str(), kept.size() + 1);
      bin.charbufferpointer_ = 1;
    }
  }
  return aborted;
}

bool Output::print_sixel(const std::filesystem::path& file_path, bool abortable) {
  if (!sess().sixel_enabled()) {
    return false;
  }
  if (std::error_code ec; !is_regular_file(file_path, ec)) {
    return false;
  }
  TextFile tf(file_path, "rb");
  const auto contents = tf.ReadFileIntoString();
  if (!print_sixel_data(contents, file_path.filename().string(), abortable)) {
    LOG(WARNING) << "print_sixel: No Sixel image (ESC P ... ESC \\) in: " << file_path.string();
    return false;
  }
  return true;
}

bool Output::print_sixel_data(std::string_view data, std::string_view display_name,
                             bool abortable) {
  auto at_exit = finally([this]() { sess().set_file_bps(0); });
  if (!sess().sixel_enabled()) {
    return false;
  }
  const auto sixel = FindSixelData(data);
  if (sixel.empty()) {
    return false;
  }

  // This image is new output, so a pause after an earlier .six doesn't skip
  // the pause after this one.
  sess().sixel_pause_pending(false);

  // Anything buffered has to go out before the image.
  flush();
  if (sess().ok_modem_stuff() && remoteIO() != nullptr) {
    // Send in pieces so file_bps throttling works as it does for text.
    constexpr std::string_view::size_type kChunkSize = 256;
    const auto cps = sess().bps() / 10;
    // steady_clock, so a clock change can't make the throttling wait wrong.
    const auto start_time = steady_clock::now();
    std::string_view::size_type num_written = 0;
    auto stopped = false;
    while (num_written < sixel.size() && !stopped) {
      if (sess().hangup() || !remoteIO()->connected()) {
        stopped = true;
        break;
      }
      // Let the caller stop a large or throttled image, as with text.
      if (abortable && SixelAbortRequested()) {
        stopped = true;
        break;
      }
      if (cps > 0) {
        while (duration_cast<milliseconds>(steady_clock::now() - start_time).count() <
                   static_cast<int64_t>(num_written) * 1000 / cps &&
               !sess().hangup() && remoteIO()->connected()) {
          os::sleep_for(milliseconds(10));
        }
      }
      const auto chunk = sixel.substr(num_written, kChunkSize);
      auto* io = remoteIO();
      // Telnet doubles IAC bytes, so a full write can return more than asked;
      // only 0 means nothing went out.
      if (io->write(chunk.data(), static_cast<unsigned int>(chunk.size())) == 0) {
        stopped = true;
        break;
      }
      num_written += chunk.size();
    }
    if (stopped && !sess().hangup() && remoteIO()->connected() &&
        num_written < sixel.size()) {
      // The image was cut short, so end it with ST (ESC \) to take the
      // terminal out of Sixel mode.
      constexpr std::string_view st = "\x1b\\";
      remoteIO()->write(st.data(), static_cast<unsigned int>(st.size()));
    }
  }

  // The local console can't draw Sixel, so show where the image went.
  if (localIO() != nullptr) {
    const auto size = SixelRasterSize(sixel);
    localIO()->Puts(size ? fmt::format("[image: {} {}x{}]", display_name,
                                       size->width, size->height)
                         : fmt::format("[image: {}]", display_name));
  }
  nl();
  // The image may have scrolled the screen; don't pause early on the next one.
  clear_lines_listed();
  return true;
}

bool Output::show_image(const std::string& data) {
  if (!sess().sixel_enabled()) {
    return false;
  }
  const printfile_opts opts(sess(), *this, data, true, true);
  std::filesystem::path name{opts.data()};
  if (!name.has_extension()) {
    name.replace_extension(".six");
  } else if (!iequals(name.extension().string(), ".six")) {
    LOG(WARNING) << "show_image: Only .six images can be shown: " << opts.data();
    return false;
  }
  const std::vector<std::filesystem::path> dirs{sess().dirs().current_menu_gfiles_directory(),
                                                sess().dirs().gfiles_directory()};
  const auto full_path_name =
      CreateFullPathToPrint(dirs, context().u(), context().config(), name.string(), true);
  return printfile_path(full_path_name);
}

bool Output::print_help_file(const std::string& filename) {
  if (!printfile(filename)) {
    bout.print("No help available.  File '{}' does not exist.\r\n", filename);
    return false;
  }
  return true;
}

void Output::print_local_file(const std::string& data) {
  printfile(data);
  bout.nl(2);
  bout.pausescr();
}

bool Output::printfile_random(const std::string& data) {
  const printfile_opts opts(sess(), *this, data, true, true);
  const auto base_fn = opts.data();
  // Same search order as printfile().  At logon the menu set is not loaded yet,
  // so current_menu_gfiles_directory() is a relative "gfiles" path; also checking
  // the configured gfiles directory avoids depending on the process cwd.
  const std::vector<std::filesystem::path> dirs{sess().dirs().current_menu_gfiles_directory(),
                                                sess().dirs().gfiles_directory()};
  for (const auto& dir : dirs) {
    if (const auto dot_zero = FilePath(dir, StrCat(base_fn, ".0")); !File::Exists(dot_zero)) {
      continue;
    }
    auto screens = 0;
    for (auto i = 0; i < 1000; i++) {
      if (const auto dot_n = FilePath(dir, StrCat(base_fn, ".", i)); File::Exists(dot_n)) {
        ++screens;
      } else {
        break;
      }
    }
    // os::random_number(max) is inclusive of max, so screens-1 picks .0 .. .(N-1).
    return printfile_path(FilePath(dir, StrCat(base_fn, ".", os::random_number(screens - 1))),
                          opts.abortable, opts.force_pause);
  }
  return false;
}

} // namespace wwiv::common
