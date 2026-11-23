/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/util/l2_lock.h"

#include "third_party/catch/include/catch.hpp"

namespace xe {
namespace kernel {
namespace util {

TEST_CASE("L2LockTable: duas CPUs no mesmo intervalo, conflito em outro",
          "[l2_lock]") {
  L2LockTable t;
  REQUIRE(t.Lock(0, 0, 0x1000, 0x2000, 1, 2) == 0);
  REQUIRE(t.Lock(0, 1, 0x1000, 0x2000, 1, 2) == 0);
  REQUIRE(t.mask(0) == 3);
  REQUIRE(t.Lock(0, 1, 0x2000, 0x2000, 0, 0) == 0xC0000001);
  REQUIRE(t.Lock(0, 1, 0x1000, 0x4000, 0, 0) == 0xC0000001);
  REQUIRE(t.address(0) == 0x1000);  // não mudou
  REQUIRE(t.mask(0) == 3);
}

TEST_CASE("L2LockTable: a entrada só é liberada quando a última CPU solta",
          "[l2_lock]") {
  L2LockTable t;
  t.Lock(0, 0, 0x1000, 0x2000, 0, 0);
  t.Lock(0, 1, 0x1000, 0x2000, 0, 0);
  t.Unlock(0, 0);
  REQUIRE(t.mask(0) == 2);
  REQUIRE(t.Lock(0, 0, 0x9000, 0x1000, 0, 0) == L2LockTable::kConflict);
  t.Unlock(0, 1);
  REQUIRE(t.mask(0) == 0);
  REQUIRE(t.address(0) == 0);
  REQUIRE(t.Lock(0, 0, 0x9000, 0x1000, 0, 0) == 0);
}

TEST_CASE("L2LockTable: soltar sem segurar e entradas independentes",
          "[l2_lock]") {
  L2LockTable t;
  t.Unlock(5, 0);  // sem trava prévia: nada acontece
  t.Lock(1, 0, 0x1000, 0x1000, 0, 0);
  t.Unlock(1, 3);  // CPU que não travou
  REQUIRE(t.mask(1) == 1);
  REQUIRE(t.Lock(2, 0, 0x7000, 0x1000, 0, 0) == 0);  // outra entrada
  REQUIRE(t.address(1) == 0x1000);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe
