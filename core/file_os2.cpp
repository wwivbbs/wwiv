/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2021-2022, WWIV Software Services             */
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
#include "core/file.h"

#include <share.h>
#include <sys/stat.h>

namespace wwiv::core {

const File::Share File::shareDenyReadWrite = static_cast<File::Share>(SH_DENYRW);
const File::Share File::shareDenyWrite = static_cast<File::Share>(SH_DENYWR);
const File::Share File::shareDenyRead = static_cast<File::Share>(SH_DENYRD);
  const File::Share File::shareDenyNone = static_cast<File::Share>(SH_DENYRD); 
  // SH_DENYNO was causing a permission denied error for some strange reason
// SH_DENYNO;

const int File::permReadWrite = (S_IREAD | S_IWRITE);

const char File::pathSeparatorChar = '\\';

} // namespace wwiv
