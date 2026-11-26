/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/device_selector_flags.h"

namespace {

using xe::kernel::util::DeviceSelectorFlagsValid;

TEST_CASE("XamShowDeviceSelectorUI: flags que o 17559 aceita", "[devsel]") {
  REQUIRE(DeviceSelectorFlagsValid(0));
  REQUIRE(DeviceSelectorFlagsValid(0x00200000));
  REQUIRE(DeviceSelectorFlagsValid(0x00400000));
  REQUIRE(DeviceSelectorFlagsValid(0x02000000));
  REQUIRE(DeviceSelectorFlagsValid(0x00010000));
}

TEST_CASE("XamShowDeviceSelectorUI: flags que o 17559 recusa", "[devsel]") {
  REQUIRE_FALSE(DeviceSelectorFlagsValid(0x80000000));
  REQUIRE_FALSE(DeviceSelectorFlagsValid(0x04000000));
  REQUIRE_FALSE(DeviceSelectorFlagsValid(0x00100000));
  REQUIRE_FALSE(DeviceSelectorFlagsValid(0x00000008));
}

}  // namespace
