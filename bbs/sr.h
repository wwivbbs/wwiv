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
#ifndef INCLUDED_BBS_SR_H
#define INCLUDED_BBS_SR_H

#include <filesystem>
#include <string>

namespace wwiv::sdk {
struct protocol_t;
}

enum class xfertype {
  xf_up,
  xf_down,
  xf_up_temp,
  xf_down_temp,
  xf_up_batch,
  xf_down_batch,
  xf_none
};

void calc_CRC(unsigned char b);
char gettimeout(long ds, bool *abort);
/** Protocol number num, or nullptr (Batch, or no such protocol). */
const wwiv::sdk::protocol_t* protocol(int num);
bool ok_prot(int nProtocolNum, xfertype xt);
std::string prot_name(int num);
/**
 * Asks the caller for a protocol for xt. Returns its number, 0 for "Don't
 * Transfer" (skip this file), or -1 to abort.
 */
int  get_protocol(xfertype xt);
void ascii_send(const std::filesystem::path& path, bool* sent, double* percent);
/**
 * Sends or receives path with protocol num: its built-in driver, or the
 * program in its command lines. *xferred says whether it worked (for an
 * external receive, whether the file arrived). percent may be nullptr.
 */
void transfer_file(int num, const std::filesystem::path& path, bool* xferred, double* percent,
                   bool sending);
void send_file(const std::filesystem::path& path, bool* sent, bool* abort,
               const std::string& sfn, int dn, long fs);
void receive_file(const std::filesystem::path& path, int* received, const std::string& sfn, int dn);


#endif
