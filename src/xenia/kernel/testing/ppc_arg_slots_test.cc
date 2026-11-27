/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/ppc_arg_slots.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("Argumentos PPC: o primeiro float vem de f1", "[shim]") {
  REQUIRE(FloatArgRegister(0) == 1);
  REQUIRE(FloatArgRegister(1) == 2);
}

TEST_CASE("Argumentos PPC: float seguido de ponteiro (ConvertFloatMet)",
          "[shim]") {
  const bool kinds[] = {true, false};
  ArgSlot slots[2] = {};
  ComputeArgSlots(kinds, 2, slots);
  REQUIRE(slots[0].is_float);
  REQUIRE(slots[0].reg == 1);
  REQUIRE_FALSE(slots[1].is_float);
  REQUIRE(slots[1].reg == 4);
}

TEST_CASE("Argumentos PPC: dword e dois floats (AdjustTilt)", "[shim]") {
  const bool kinds[] = {false, true, true};
  ArgSlot slots[3] = {};
  ComputeArgSlots(kinds, 3, slots);
  REQUIRE(slots[0].reg == 3);
  REQUIRE(slots[1].reg == 1);
  REQUIRE(slots[2].reg == 2);
}

TEST_CASE("Argumentos PPC: so um float (BeamAngle, AutoTilt)", "[shim]") {
  const bool kinds[] = {true};
  ArgSlot slots[1] = {};
  ComputeArgSlots(kinds, 1, slots);
  REQUIRE(slots[0].is_float);
  REQUIRE(slots[0].reg == 1);
}

}  // namespace
