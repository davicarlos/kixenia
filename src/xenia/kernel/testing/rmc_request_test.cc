/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/rmc_request.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("RmcDeviceRequest: tipo 0 grava estado não conectado", "[rmc]") {
  RmcResult r = HandleRmcRequest(true, 0);
  REQUIRE(r.status == kRmcStatusSuccess);
  REQUIRE(r.write_state);
  REQUIRE(kRmcStateNotConnected == 0);
}

TEST_CASE("RmcDeviceRequest: demais tipos falham na hora, sem PENDING",
          "[rmc]") {
  for (uint16_t type : {1, 2, 5, 6, 9, 0xB}) {
    RmcResult r = HandleRmcRequest(true, type);
    REQUIRE(r.status == kRmcStatusDeviceNotConnected);
    REQUIRE((r.status & 0x80000000u) != 0);
    REQUIRE(r.status != 0x103);
    REQUIRE_FALSE(r.write_state);
  }
}

TEST_CASE("RmcDeviceRequest: ponteiro nulo", "[rmc]") {
  RmcResult r = HandleRmcRequest(false, 0);
  REQUIRE(r.status == kRmcStatusInvalidParameter);
  REQUIRE_FALSE(r.write_state);
}

}  // namespace
