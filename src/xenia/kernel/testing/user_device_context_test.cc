/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/user_device_context.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XamUserGetDeviceContext: usuário >= 4 falha sem escrever",
          "[devctx]") {
  for (uint32_t user : {4u, 0xFEu, 0xFFu}) {
    auto r = UserDeviceContext(user, 0, true, true);
    REQUIRE(r.status == 0x8007048F);
    REQUIRE_FALSE(r.write);
  }
}

TEST_CASE("XamUserGetDeviceContext: sem headset a classe 1 falha", "[devctx]") {
  auto r = UserDeviceContext(0, 1, true, true);
  REQUIRE(r.status == 0x8007048F);
  REQUIRE_FALSE(r.write);
}

TEST_CASE("XamUserGetDeviceContext: microfone só com o cvar", "[devctx]") {
  REQUIRE(UserDeviceContext(0, 4, true, false).status == 0x8007048F);
  auto r = UserDeviceContext(0, 4, true, true);
  REQUIRE(r.status == 0);
  REQUIRE(r.write);
  REQUIRE(r.context == 0x60000000);
}

TEST_CASE("XamUserGetDeviceContext: controle do usuário logado", "[devctx]") {
  auto r = UserDeviceContext(2, 0, true, false);
  REQUIRE(r.status == 0);
  REQUIRE(r.write);
  REQUIRE(r.context == 2);
  REQUIRE(UserDeviceContext(1, 0, false, false).status == 0x8007048F);
}

}  // namespace
