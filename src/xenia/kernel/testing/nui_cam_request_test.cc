/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/nui_cam_request.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XamNuiGetTrueColorInfo: status da câmera", "[nui]") {
  REQUIRE(NuiCamRequestResult(kCamStatusDeviceNotConnected) == 0xD000009D);
  REQUIRE(NuiCamRequestResult(0xC000000D) == 0xD000000D);
  REQUIRE(NuiCamRequestResult(0) == 0);
  REQUIRE(NuiCamRequestResult(0x103) == 0);
}

}  // namespace
