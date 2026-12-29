/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*         Copyright (C)2020-2022, WWIV Software Services                 */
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

// WWIV5 NetworkC
#include "core/command_line.h"
#include "core/file.h"
#include "core/findfiles.h"
#include "core/log.h"
#include "core/os.h"
#include "core/scope_exit.h"
#include "core/semaphore_file.h"
#include "core/stl.h"
#include "core/strings.h"
#include "fmt/printf.h"
#include "net_core/net_cmdline.h"
#include "sdk/net/callout.h"
#include "sdk/config.h"
#include "sdk/status.h"
#include "sdk/fido/fido_directories.h"
#include "sdk/filenames.h"
#include "sdk/files/dirs.h"
#include "sdk/files/files.h"
#include "sdk/files/tic.h"
#include "sdk/files/tic_auto_add.h"
#include "sdk/net/packets.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

using namespace wwiv::core;
using namespace wwiv::net;
using namespace wwiv::strings;
using namespace wwiv::sdk;
using namespace wwiv::sdk::net;
using namespace wwiv::sdk::fido;
using namespace wwiv::stl;
using namespace wwiv::os;
using namespace wwiv::sdk::fido;

static void ShowHelp(const NetworkCommandLine& cmdline) {
  std::cout << cmdline.GetHelp() << std::endl;
  exit(1);
}

bool process_ftn_tic(const Config& config, const Network& net, bool save_tic_files, bool skip_delete) {
  if (!net.fido.process_tic) {
    LOG(WARNING) << "TIC processing disabled for network: " << net.name;
    return false;
  }
  const FtnDirectories ftn_directories(config.root_directory(), net);
  files::Dirs dirs(config.datadir(), config.max_backups());
  // Load dirs.json directly instead of Dirs::Load(), which falls back to the
  // legacy dirs.dat (without ACS, conferences, or AREA_TAGs) and would risk
  // overwriting dirs.json if auto-add saved it.
  std::vector<files::directory_t> json_dirs;
  if (!files::Dirs::LoadFromJSON(config.datadir(), DIRS_JSON, json_dirs)) {
    LOG(ERROR) << "Unable to load " << DIRS_JSON << ".";
    return false;
  }
  dirs.set_dirs(json_dirs);
  files::FileApi api(config.datadir());
  // Settings for creating file areas for AREA_TAGs that are not mapped yet.
  const auto auto_add = files::LoadTicAutoAddSettings(config, net);

  FindFiles ff(FilePath(ftn_directories.tic_dir(), "*.tic"), FindFiles::FindFilesType::files);
  auto first = true;
  const files::TicParser parser(ftn_directories.tic_dir());
  for (const auto& f : ff) {
    auto ot = parser.parse(f.name);
    if (!ot) {
      continue;
    }
    auto t = ot.value();
    // The file name comes from a TIC received over the network, so only accept a
    // plain file name. Otherwise a crafted name such as ../../etc/passwd could
    // make networkt move a file from outside the TIC directory into a file area.
    if (!files::IsValidTicFileName(t.file)) {
      LOG(ERROR) << "Invalid file name in tic file: " << f.name << "; file: " << t.file;
      continue;
    }
    if (!t.IsValid()) {
      continue;
    }
    auto od = FindFileAreaForTic(dirs, t, net);
    if (!od && auto_add.enabled) {
      // Create the file area for this AREA_TAG, save it to dirs.json, and use it
      // for this TIC. Later TICs for the same tag find it in dirs.
      od = files::AutoAddFileAreaForTic(dirs, t, net, config.datadir(), auto_add);
    }
    if (!od) {
      LOG(ERROR) << "Unable to find AREA_TAG for tic file: TAG: " << t.area << "; file; " << f.name;
      continue;
    }
    auto d = od.value();
    auto fa = api.CreateOrOpen(d);
    if (!fa) {
      LOG(ERROR) << "Unable to open file area: " << d.filename;
      continue;
    }
    if (first) {
      LOG(INFO) << "------------------------------------------------------------------------------";
      first = false;
    }
    // Use t.file, not r, because r is the lower-cased, unaligned filename, and the
    // file in the TIC directory keeps the exact case from the TIC.
    const auto src = FilePath(ftn_directories.tic_dir(), t.file);
    // f.name is the name of the TIC file
    const auto tic = FilePath(ftn_directories.tic_dir(), f.name);
    const auto ofn = files::FindFileNameForTic(*fa, d.path, t.file);
    if (!ofn) {
      // Keep the TIC file so the file is retried on the next run.
      LOG(ERROR) << "No unused 8.3 name for: " << t.file << " in file area: " << d.filename;
      continue;
    }
    const auto& fn = ofn.value();
    if (const auto line = files::TicOriginalNameLine(t.file); !line.empty()) {
      t.ldesc.push_back(line);
    }
    auto op = fa->FindFile(fn);
    files::FileRecord r;
    r.set_filename(fn);
    r.set_description(t.desc);
    r.set_extended_description(!t.ldesc.empty());
    // t.size(), t.date(), and the timestamp below may read src from disk, so
    // compute them before src is moved out of the TIC directory.
    r.set_numbytes(t.size());
    r.set_date(t.date());
    r.set_uploaded_by("WWIV Tic Processor");
    const auto actual_t = File::last_write_time(src);
    r.set_actual_date(DateTime::from_time_t(actual_t));
    const auto ext_desc = JoinStrings(t.ldesc, "\r\n");
    const auto dest = FilePath(d.path, r);

    // Transfer the file before changing the file area, so a failed copy or move
    // does not leave a record for a file that never arrived.
    if (save_tic_files) {
      LOG(INFO) << "Not moving file, just copy, --save_tic_files == true";
      if (!File::Copy(src, dest)) {
        LOG(ERROR) << "Unable to copy file: " << src.string() << " to: " << dest.string();
        continue;
      }
    } else {
      LOG(INFO) << "Moving file to: " << dest.string();
      if (!File::Move(src, dest)) {
        // Keep the TIC file so the file is retried on the next run.
        LOG(ERROR) << "Unable to move file: " << src.string() << " to: " << dest.string();
        continue;
      }
    }

    if (op.has_value()) {
      LOG(INFO) << "File already exists in file area";
      LOG(INFO) << "** Updating: "  << r;
      if (!fa->UpdateFile(r, op.value(), ext_desc)) {
        LOG(ERROR) << "Failed to update File: " << fn;
        continue;
      }
    } else {
      LOG(INFO) << "** Adding  :" << r;
      if (!fa->AddFile(r, ext_desc)) {
        LOG(ERROR) << "Error adding file: " << r;
        continue;
      }
    }
    // UpdateFile, like AddFile, only changes the in-memory file area, so save it
    // here for both new and updated files.
    if (!fa->Save()) {
      LOG(ERROR) << "Error saving file area: " << d.filename;
      continue;
    }
    // Display information about the file;
    LOG(INFO) << "Area Name  : " << t.area;
    LOG(INFO) << "Area Desc  : " << t.area_description;
    LOG(INFO) << "File Name  : " << r;
    LOG(INFO) << "Description: " << t.desc;
    LOG(INFO) << "Ext Desc   : ";
    const auto v = SplitString(ext_desc, "\r\n", true);
    for (const auto& l : v) {
      LOG(INFO) << "    " << l;
    }
    LOG(INFO) << "------------------------------------------------------------------------------";
    // Only remove the TIC file after the file area has been saved.
    if (!save_tic_files && !skip_delete) {
      File::Remove(tic);
    }
  }
  return true;
}

int networkt_main(const NetworkCommandLine& net_cmdline) {
  try {
    const auto& net = net_cmdline.network();

    StatusMgr sm(net_cmdline.config().datadir(), [](int) {});
    const auto status = sm.get_status();

    switch (net.type) {
    case network_type_t::ftn: {
      const auto save_tic_files = net_cmdline.cmdline().barg("save_tic_files");
      const auto skip_delete = net_cmdline.skip_delete();
      if (!process_ftn_tic(net_cmdline.config(), net, save_tic_files, skip_delete)) {
        return 1;
      }
    } break;
    case network_type_t::wwivnet:
      LOG(ERROR) << "TIC support not implemented for WWIVnet";
      return 1;
    case network_type_t::internet:
      LOG(ERROR) << "TIC support not implemented for Internet";
      return 1;
    case network_type_t::news:
      LOG(ERROR) << "TIC support not implemented for NNTP";
      return 1;
    default:
      LOG(ERROR) << "Unknown network type: " << static_cast<int>(net.type);
      return 1;
    }

    return 0;
  } catch (const std::exception& e) {
    LOG(ERROR) << "ERROR: [network" << net_cmdline.net_cmd() << "]: " << e.what();
  }
  return 2;
}

int main(int argc, char** argv) {
  LoggerConfig config(LogDirFromConfig);
  Logger::Init(argc, argv, config);

  auto at_exit = finally(Logger::ExitLogger);
  CommandLine cmdline(argc, argv, "net");
  cmdline.add_argument({"process_instance", "Also process pending files for BBS instance #", "0"});
  cmdline.add_argument(BooleanCommandLineArgument{
      "save_tic_files", 'S', "Save TIC files, do not delete TIC and archives", false});

  const NetworkCommandLine net_cmdline(cmdline, 't');
  if (!net_cmdline.IsInitialized() || net_cmdline.cmdline().help_requested()) {
    ShowHelp(net_cmdline);
    return 1;
  }
  try {
    auto semaphore = SemaphoreFile::try_acquire(net_cmdline.semaphore_path(),
                                                net_cmdline.semaphore_timeout());
    return networkt_main(net_cmdline);
  } catch (const semaphore_not_acquired& e) {
    LOG(ERROR) << "ERROR: [network" << net_cmdline.net_cmd()
               << "]: Unable to Acquire Network Semaphore: " << e.what();
  }
}