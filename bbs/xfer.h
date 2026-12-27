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
#ifndef INCLUDED_BBS_XFER_H
#define INCLUDED_BBS_XFER_H

#include "core/file.h"
#include <string>

namespace wwiv::sdk::files {
struct directory_t;
class FileRecord;
}

/** return true if file_name is in the queue */
bool check_ul_event(int directory_num, const wwiv::sdk::files::FileRecord& f);
bool okfn(const std::string& filename);
void print_devices();
int list_arc_out(const std::string& file_name, const std::string& dir);
bool ratio_ok();
bool dcs();
void dliscan1(int directory_num);
void dliscan1(const wwiv::sdk::files::directory_t& dir);
void dliscan();
std::string aligns(const std::string& file_name);
void printinfo(const wwiv::sdk::files::FileRecord& f, bool* abort);
void printtitle(bool* abort);
std::string file_mask(const std::string& prompt);
std::string file_mask();
void listfiles();
void nscandir(uint16_t nDirNum, bool& need_title, bool* abort);
void nscanall();
// Records that the user started an all-dirs (N) new file scan at daten.
void record_new_file_scan(daten_t daten);
// Session new file scan cutoff at logon: the stored nscan_daten, or, for a user
// who has never run an all-dirs new file scan (nscan_daten == 0), 00:00:00 local time today.
daten_t nscandate_for_logon(daten_t nscan_daten, daten_t now);
// User's stored nscan_daten at logoff: the time of this session's all-dirs new
// file scan if one was run, otherwise the stored value unchanged.
daten_t nscan_daten_for_logoff(daten_t nscan_daten, bool scanned_files, daten_t scanned_daten);
void searchall();
int recno(const std::string& file_mask);
int nrecno(const std::string& file_mask, int start_recno);
int printfileinfo(const wwiv::sdk::files::FileRecord& f,
                  const wwiv::sdk::files::directory_t& dir);
void remlist(const std::string& file_name);

#endif 
