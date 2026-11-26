/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/xex_privilege.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XexCheckExecutablePrivilege: campo por grupo de 32",
          "[privilege]") {
  REQUIRE(PrivilegeHeaderKey(6) == 0x00030000);
  REQUIRE(PrivilegeHeaderKey(31) == 0x00030000);
  REQUIRE(PrivilegeHeaderKey(32) == 0x00030100);
  REQUIRE(PrivilegeHeaderKey(63) == 0x00030100);
  REQUIRE(PrivilegeHeaderKey(64) == 0x00030200);
}

TEST_CASE("XexCheckExecutablePrivilege: bit dentro do grupo", "[privilege]") {
  REQUIRE(PrivilegeMask(6) == 0x40);
  REQUIRE(PrivilegeMask(32) == 0x1);
  REQUIRE(PrivilegeMask(45) == 0x2000);
}

}  // namespace
