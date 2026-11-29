/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*               Copyright (C)2014-2022, WWIV Software Services           */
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
#include "core/log.h"
#include "core/semaphore_file.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "core/textfile.h"
#include "gtest/gtest.h"
#include <chrono>
#include <string>


using namespace wwiv::core;
using namespace wwiv::strings;

TEST(SemaphoreFileTest, AlreadyAcqired) {
  const wwiv::core::test::FileHelper file;
  const auto& tmp = file.TempDir();
  std::filesystem::path path;
  {
    // Will throw if it can't acquire.
    const auto ok =
        SemaphoreFile::try_acquire(FilePath(tmp, "x.sem"), "", std::chrono::milliseconds(100));

    path = ok.path();
    LOG(INFO) << "fd: " << ok.fd() << "; fn: " << path;

    EXPECT_TRUE(File::Exists(path));

    try {
      auto nok =
          SemaphoreFile::try_acquire(FilePath(tmp, "x.sem"), "", std::chrono::milliseconds(10));
      FAIL() << "semaphore_not_acquired expected";
    } catch (const wwiv::core::semaphore_not_acquired&) {
      // expected to happen.
    }
  }
  EXPECT_FALSE(File::Exists(path)) << path;
}

TEST(SemaphoreFileTest, Smoke) {
  const wwiv::core::test::FileHelper file;
  const auto& tmp = file.TempDir();
  // Will throw if it can't acquire.
  const auto ok =
      SemaphoreFile::try_acquire(FilePath(tmp, "x.sem"), "", std::chrono::milliseconds(100));

  const auto& fn = ok.path();
  LOG(INFO) << "fd: " << ok.fd() << "; fn: " << fn;

  EXPECT_TRUE(File::Exists(fn)) << fn;
}

TEST(SemaphoreFileTest, OldFile) {
  static const std::string kHelloWorld = "Hello World";
  wwiv::core::test::FileHelper file;
  const auto path = file.CreateTempFile("x.sem", kHelloWorld);  

  // Make it ~ one day ago
  auto l = File::last_write_time(path);
  l -= (60 * 60 * 25);
  ASSERT_TRUE(File::set_last_write_time(path, l));

  // Will throw if it can't acquire.
  const auto ok =
    SemaphoreFile::try_acquire(path, "", std::chrono::milliseconds(100));

  const auto& fn = ok.path();
  LOG(INFO) << "fd: " << ok.fd() << "; fn: " << fn;

  EXPECT_TRUE(File::Exists(fn)) << fn;
}

TEST(SemaphoreFileTest, Rewrite) {
  const wwiv::core::test::FileHelper file;
  auto sem = SemaphoreFile::try_acquire(FilePath(file.TempDir(), "x.sem"), "a longer first text",
                                        std::chrono::milliseconds(100));
  EXPECT_TRUE(sem.rewrite("short"));
#ifndef _WIN32
  // Windows won't open it again by name while it's held.
  {
    TextFile tf(sem.path(), "rt");
    EXPECT_EQ("short", tf.ReadFileIntoString());
  }
  EXPECT_TRUE(sem.rewrite("a much longer second text"));
  TextFile tf(sem.path(), "rt");
  EXPECT_EQ("a much longer second text", tf.ReadFileIntoString());
#else
  EXPECT_TRUE(sem.rewrite("a much longer second text"));
#endif
}
