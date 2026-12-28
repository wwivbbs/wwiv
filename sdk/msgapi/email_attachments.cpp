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
#include "sdk/msgapi/email_attachments.h"

#include "core/datafile.h"
#include "core/file.h"
#include "core/strings.h"
#include "sdk/filenames.h"

namespace wwiv::sdk::msgapi {

using namespace wwiv::core;
using namespace wwiv::strings;

// The id of a record whose file was removed.
static constexpr daten_t REMOVED = 0;

// The number of the first record with this id. Leaves the record in fsr.
static std::optional<int> find_record(DataFile<filestatusrec>& file, daten_t id,
                                      filestatusrec& fsr) {
  const auto num_records = static_cast<int>(file.number_of_records());
  for (auto i = 0; i < num_records; i++) {
    if (file.Read(i, &fsr) && static_cast<daten_t>(fsr.id) == id) {
      // Nothing ends the name if it fills the field.
      fsr.filename[sizeof(fsr.filename) - 1] = '\0';
      return i;
    }
  }
  return std::nullopt;
}

EmailAttachments::EmailAttachments(const std::filesystem::path& datadir)
    : path_(FilePath(datadir, ATTACH_DAT)) {}

std::optional<filestatusrec> EmailAttachments::find(daten_t daten) const {
  if (daten == REMOVED) {
    return std::nullopt;
  }
  DataFile<filestatusrec> file(path_, File::modeBinary | File::modeReadOnly);
  filestatusrec fsr{};
  if (!file || !find_record(file, daten, fsr)) {
    return std::nullopt;
  }
  return fsr;
}

bool EmailAttachments::Add(daten_t daten, const std::string& filename, uint32_t size) {
  filestatusrec fsr{};
  if (daten == REMOVED || filename.empty() || filename.size() >= sizeof(fsr.filename)) {
    return false;
  }
  DataFile<filestatusrec> file(path_,
                               File::modeBinary | File::modeCreateFile | File::modeReadWrite);
  if (!file) {
    return false;
  }
  const auto removed = find_record(file, REMOVED, fsr);
  const auto recno = removed.value_or(static_cast<int>(file.number_of_records()));
  fsr = {};
  to_char_array(fsr.filename, filename);
  fsr.id = static_cast<decltype(fsr.id)>(daten);
  fsr.numbytes = size;
  return file.Write(recno, &fsr);
}

std::optional<filestatusrec> EmailAttachments::Remove(daten_t daten) {
  if (daten == REMOVED) {
    return std::nullopt;
  }
  DataFile<filestatusrec> file(path_, File::modeBinary | File::modeReadWrite);
  if (!file) {
    return std::nullopt;
  }
  filestatusrec fsr{};
  const auto recno = find_record(file, daten, fsr);
  if (!recno) {
    return std::nullopt;
  }
  auto removed = fsr;
  removed.id = REMOVED;
  if (!file.Write(*recno, &removed)) {
    return std::nullopt;
  }
  return fsr;
}

} // namespace wwiv::sdk::msgapi
