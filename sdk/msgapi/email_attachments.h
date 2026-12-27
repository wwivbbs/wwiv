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
#ifndef INCLUDED_SDK_MSGAPI_EMAIL_ATTACHMENTS_H
#define INCLUDED_SDK_MSGAPI_EMAIL_ATTACHMENTS_H

#include "core/datetime.h"
#include "sdk/vardec.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace wwiv::sdk::msgapi {

/**
 * The list of files attached to mail, in data/attach.dat. A file belongs to the mail with the
 * same time stamp, which has status_file set. This doesn't touch the files themselves.
 */
class EmailAttachments {
public:
  explicit EmailAttachments(const std::filesystem::path& datadir);

  /** The file attached to the mail with this time stamp. */
  [[nodiscard]] std::optional<filestatusrec> find(daten_t daten) const;

  /** Adds a file, using the record of a removed one if there is one. */
  [[nodiscard]] bool Add(daten_t daten, const std::string& filename, uint32_t size);

  /** Removes the file attached to the mail with this time stamp, and returns what it was. */
  std::optional<filestatusrec> Remove(daten_t daten);

private:
  const std::filesystem::path path_;
};

} // namespace wwiv::sdk::msgapi

#endif
