/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2026, WWIV Software Services             */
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
#ifndef INCLUDED_SDK_MSGAPI_SUB_FILE_H
#define INCLUDED_SDK_MSGAPI_SUB_FILE_H

#include "core/datafile.h"
#include "sdk/vardec.h"
#include <filesystem>
#include <optional>

namespace wwiv::sdk::msgapi {

/**
 * An open *.sub file: a header, and then the posts of the sub, numbered from 1. The text of the
 * posts is in another file, see Type2Text.
 *
 * Other nodes can add and delete posts whenever the file isn't open.
 */
class SubFile final {
public:
  enum class Access {
    read,
    write,
    // Like write, but also creates the file or its header if it doesn't have one.
    create
  };
  SubFile(const std::filesystem::path& path, Access access);

  [[nodiscard]] bool IsOpen() const { return file_.ok(); }

  // The header. If a 4.x BBS made it, returns the 5.x header that the next add or remove writes.
  // Returns nothing if the file is empty.
  [[nodiscard]] std::optional<subfile_header_t> header();
  [[nodiscard]] int number_of_posts();

  [[nodiscard]] std::optional<postrec> read(int num);
  // Replaces post num.
  bool write(int num, const postrec& p);
  // Adds p after the last post.
  [[nodiscard]] bool add(const postrec& p);
  // Removes post num, but not its text. The posts after it move down by one.
  [[nodiscard]] bool remove(int num);

  // Sets num to where post p is now, looking for it from num. Returns false if it's gone, with num
  // set to a post next to where it was, or 0.
  [[nodiscard]] bool find(int& num, const postrec& p);

private:
  // The size of the open file, or -1. File::length() looks at the path, and returns 0 if it can't.
  core::File::size_type size();
  bool write_header(subfile_header_t h);

  core::DataFile<postrec> file_;
};

} // namespace wwiv::sdk::msgapi

#endif
