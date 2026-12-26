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
#include "bbs/message_file.h"

#include "bbs/bbs.h"
#include "common/output.h"
#include "core/file.h"
#include "core/strings.h"
#include "local_io/keycodes.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/msgapi/type2_text.h"
#include "sdk/status.h"
#include <optional>
#include <string>

using namespace wwiv::core;
using namespace wwiv::sdk;
using namespace wwiv::sdk::msgapi;
using namespace wwiv::strings;

static Type2Text OpenText(const std::string& filename) {
  // Sees if another node changed the posts, which resynch needs to know.
  a()->status_manager()->reload_status();
  return Type2Text(FilePath(a()->config()->msgsdir(), StrCat(filename, FILENAME_DAT_EXTENSION)));
}

// Tells the other nodes that the posts changed.
static void increment_posts_changed() {
  a()->status_manager()->Run([](Status& s) { s.increment_filechanged(Status::file_change_posts); });
}

void remove_link(const messagerec* msg, const std::string& fileName) {
  if (msg->storage_type == STORAGE_TYPE && OpenText(fileName).remove_link(*msg)) {
    increment_posts_changed();
  }
}

bool savefile(const std::string& text, messagerec* msg, const std::string& fileName) {
  switch (msg->storage_type) {
  case 0:
  case 1:
    return true;
  case STORAGE_TYPE: {
    // End the text with a ^Z, which readfile removes. WWIV 4.x needs it.
    auto contents = text;
    if (!contents.ends_with(wwiv::local::io::CZ)) {
      contents.push_back(wwiv::local::io::CZ);
    }
    const auto saved = OpenText(fileName).savefile(contents);
    if (!saved) {
      LOG(ERROR) << "Unable to save message to " << fileName;
      msg->stored_as = 0xffffffff;
      return false;
    }
    msg->stored_as = saved->stored_as;
    increment_posts_changed();
    return true;
  }
  default:
    bout.printf("WWIV:ERROR:msgbase.cpp: Save - storage_type=%u!\r\n", msg->storage_type);
    msg->stored_as = 0xffffffff;
    return false;
  }
}

std::optional<std::string> readfile(const messagerec* msg, const std::string& fileName) {
  if (msg->storage_type != STORAGE_TYPE) {
    return std::nullopt;
  }
  auto text = OpenText(fileName).readfile(*msg);
  // Block 0 isn't used, so there's no text there.
  if (text && msg->stored_as % GAT_NUMBER_ELEMENTS == 0) {
    bout.outstr("\r\nNo message found.\r\n\n");
    return std::nullopt;
  }
  return text;
}
