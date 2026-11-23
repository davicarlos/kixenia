/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/ob_title_object.h"

namespace {

using xe::kernel::util::ObHeaderFlagsIsTitleObject;

TEST_CASE("ObIsTitleObject: bit 0x10 das flags (kernel 1888)", "[ob]") {
  REQUIRE(ObHeaderFlagsIsTitleObject(0x0010) == 1);
  REQUIRE(ObHeaderFlagsIsTitleObject(0x0015) == 1);
  REQUIRE(ObHeaderFlagsIsTitleObject(0x8010) == 1);
  REQUIRE(ObHeaderFlagsIsTitleObject(0x0000) == 0);
  REQUIRE(ObHeaderFlagsIsTitleObject(0x0001) == 0);
  REQUIRE(ObHeaderFlagsIsTitleObject(0xFFEF) == 0);
}

}  // namespace
