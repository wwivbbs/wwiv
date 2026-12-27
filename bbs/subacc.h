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
#ifndef INCLUDED_BBS_SUBACC_H
#define INCLUDED_BBS_SUBACC_H

#include <cstdint>

struct postrec;

namespace wwiv::sdk::msgapi {
class Message;
struct MessageAreaOptions;
} // namespace wwiv::sdk::msgapi

void close_sub();
bool open_sub(bool wr);
uint32_t WWIVReadLastRead(int sub_number);
bool iscan1(int si);
int iscan(int b);
postrec* get_post(int mn);
void delete_message(int mn);
// Deletes post p from the current sub, looking for it from *msgnum, which is set to its
// number. The sub must not be open. Returns false, deleting nothing, if p isn't there.
[[nodiscard]] bool delete_post(int* msgnum, const postrec& p);
void write_post(int mn, postrec * pp);
void add_post(postrec * pp);
// Adds a new message to the current sub with MessageArea::AddMessage. Returns false if it can't.
[[nodiscard]] bool add_message(wwiv::sdk::msgapi::Message& message,
                               const wwiv::sdk::msgapi::MessageAreaOptions& options);
// Sets msgnum to where post pp of the current sub is now, since another node may have added or
// deleted posts. If pp is null, looks for the post that was last read, if that was msgnum.
// Returns false if the post is gone, with msgnum set to the post before it, or 0.
bool resynch(int* msgnum, const postrec* pp);

namespace wwiv::bbs {

class OpenSub {
public:
  OpenSub(bool write_allowed): opened_(open_sub(write_allowed)) {}
  ~OpenSub() { if (opened_) { close_sub(); } }
private:
  bool opened_;
};

}

#endif  // __INCLUDED_BBS_SUBACC_H__