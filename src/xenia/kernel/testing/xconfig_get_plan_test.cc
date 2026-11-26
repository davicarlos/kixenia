/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/xconfig_get_plan.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("ExGetXConfigSetting: consulta de tamanho dá 0xC0000023 com o "
          "tamanho",
          "[xconfig]") {
  auto p = PlanXConfigGet(3, false, 0, true, 4);
  REQUIRE(p.status == 0xC0000023);
  REQUIRE(p.write_required);
  REQUIRE_FALSE(p.copy);
}

TEST_CASE("ExGetXConfigSetting: buffer pequeno grava o tamanho real",
          "[xconfig]") {
  auto p = PlanXConfigGet(3, true, 2, true, 4);
  REQUIRE(p.status == 0xC0000023);
  REQUIRE(p.write_required);
}

TEST_CASE("ExGetXConfigSetting: buffer nulo sem tamanho de saída",
          "[xconfig]") {
  REQUIRE(PlanXConfigGet(3, false, 0, false, 4).status == 0xC00000F1);
  REQUIRE(PlanXConfigGet(3, false, 4, true, 4).status == 0xC00000F1);
}

TEST_CASE("ExGetXConfigSetting: categoria >= 12 e leitura normal",
          "[xconfig]") {
  REQUIRE(PlanXConfigGet(12, true, 4, true, 4).status == 0xC00000EF);
  REQUIRE_FALSE(PlanXConfigGet(12, true, 4, true, 4).write_required);
  auto ok = PlanXConfigGet(3, true, 8, false, 4);
  REQUIRE(ok.status == 0);
  REQUIRE(ok.copy);
  REQUIRE_FALSE(ok.write_required);
  REQUIRE(PlanXConfigGet(3, false, 0, true, 0).status == 0);
}

}  // namespace
