/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*           Copyright (C)2014-2022, WWIV Software Services               */
/*                                                                        */
/*    Licensed  under the  Apache License, Version  2.0 (the "License");  */
/*    you may not use this  file  except in compliance with the License.  */
/*    You may obtain a copy of the License at                             */
/*                                                                        */
/*                http://www.apache.org/licenses/LICENSE-2.0              */
/*                                                                        */
/*    Unless  required  by  applicable  law  or agreed to  in  writing,   */
/*    software  distributed  under  the  License  is  distributed on an   */
/*    "AS IS"  BASIS, WIT`OUT  WARRANTIES  OR  CONDITIONS OF ANY  KIND,   */
/*    either  express  or implied.  See  the  License for  the specific   */
/*    language governing permissions and limitations under the License.   */
/*                                                                        */
/**************************************************************************/
#include "bbs/bbs_helper.h"

#include "bbs/application.h"
#include "bbs/bbs.h"
#include "core/datafile.h"
#include "core/file.h"
#include "sdk/config.h"
#include "sdk/filenames.h"
#include "sdk/menus/menu_set.h"
#include "sdk/vardec.h"

#include <memory>
#include <stdexcept>

using namespace wwiv::core;
using namespace wwiv::sdk;

BbsHelper::BbsHelper() : CommonHelper(42) {
  // Application deletes both I/O objects.
  app_.reset(CreateSession(io_->take_local_io().release()));
  app_->SetCommForTest(io_->take_remote_io().release());
  app_->set_config_for_test(*config_);
  app_->sess().instance_number(42);
}

void BbsHelper::SetUp() {
  CommonHelper::SetUp();
}

void BbsHelper::CreateStatusFile() const {
  statusrec_t status{};
  // 0 isn't a valid qscan.
  status.qscanptr = 2;
  DataFile<statusrec_t> f(FilePath(config().datadir(), STATUS_DAT),
                          File::modeBinary | File::modeCreateFile | File::modeReadWrite);
  if (!f || !f.Write(0, &status)) {
    throw std::runtime_error("failed to create status.dat");
  }
}

Config& BbsHelper::config() const {
  return *app_->config();
}

wwiv::common::SessionContext& BbsHelper::sess() {
  return app_->sess();
}

User* BbsHelper::user() {
  return app_->user();  
}

const User* BbsHelper::user() const {
  return app_->user();  
}

wwiv::common::Context& BbsHelper::context() {
  return app_->context();
}
