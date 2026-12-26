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
#ifndef INCLUDED_BBS_QWK_QWK_EMAIL_H
#define INCLUDED_BBS_QWK_QWK_EMAIL_H

#include "bbs/readmail.h"

namespace wwiv::bbs::qwk {

struct qwk_state;

void qwk_email_text(const char *text, char *title, char *to);
// Deletes the mail that qwk_gather_email returned.
void qwk_remove_email(MailList& mail);
// Puts the mail to the online user in the packet, and returns it.
MailList qwk_gather_email(qwk_state* qwk_info);
}

#endif
