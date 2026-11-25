/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/xinput_caps_plan.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XamInputGetCapabilitiesEx: versão em 16 bits", "[xinput]") {
  REQUIRE(PlanXInputCapabilitiesEx(2, 0, 1).early_error == 50);
  REQUIRE(PlanXInputCapabilitiesEx(0x10001, 0, 1).early_error == 0);
  REQUIRE(PlanXInputCapabilitiesEx(0, 0, 1).early_error == 0);
}

TEST_CASE("XamInputGetCapabilitiesEx: usuário fora de 0..3 não é fixado",
          "[xinput]") {
  REQUIRE(PlanXInputCapabilitiesEx(1, 0xFF, 1).early_error == 0x48F);
  REQUIRE(PlanXInputCapabilitiesEx(1, 4, 1).early_error == 0x48F);
  // O bit ANY_USER não muda o usuário.
  auto plan = PlanXInputCapabilitiesEx(1, 2, 0x40000001);
  REQUIRE(plan.early_error == 0);
}

TEST_CASE("XamInputGetCapabilitiesEx: flags", "[xinput]") {
  REQUIRE(PlanXInputCapabilitiesEx(1, 0, 0).flags == 3);
  REQUIRE(PlanXInputCapabilitiesEx(1, 0, 4).early_error == 1627);
  REQUIRE(PlanXInputCapabilitiesEx(1, 0, 0x40000000).early_error == 1627);
  // Sem bits reconhecidos vale 1627 mesmo com usuário inválido.
  REQUIRE(PlanXInputCapabilitiesEx(1, 0xFF, 4).early_error == 1627);
}

}  // namespace
