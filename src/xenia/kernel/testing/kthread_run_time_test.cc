/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/kthread_run_time.h"

namespace {

using xe::kernel::util::ChargeRunTimeTicks;

TEST_CASE("KTHREAD+0x58: 5000 ticks vencem o tempo limite do Ski Race",
          "[kthread]") {
  uint32_t run_time = 1234;
  const uint32_t snapshot = run_time;
  uint32_t last = 100;
  for (uint32_t now = 101; now <= 100 + 4999; ++now) {
    run_time = ChargeRunTimeTicks(run_time, last, now);
    last = now;
  }
  REQUIRE(run_time - snapshot == 4999);
  run_time = ChargeRunTimeTicks(run_time, last, last + 1);
  REQUIRE(run_time - snapshot >= 5000);
}

TEST_CASE("KTHREAD+0x58: disparo atrasado e volta do contador", "[kthread]") {
  REQUIRE(ChargeRunTimeTicks(10, 50, 53) == 13);
  REQUIRE(ChargeRunTimeTicks(10, 0xFFFFFFFEu, 3) == 15);
  REQUIRE(ChargeRunTimeTicks(0xFFFFFFFFu, 0, 2) == 1);
}

}  // namespace
