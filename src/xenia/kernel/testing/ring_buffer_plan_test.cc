/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/gpu/ring_buffer_plan.h"

namespace {

using xe::gpu::PlanPrimaryRingBuffer;

TEST_CASE("PlanPrimaryRingBuffer accepts an ordinary ring buffer", "[gpu]") {
  auto plan = PlanPrimaryRingBuffer(0x1000, 15);
  REQUIRE(plan.ok);
  REQUIRE(plan.size_bytes == (1u << 18));
  // A pointer through the other views of the physical memory is masked.
  plan = PlanPrimaryRingBuffer(0xA0001000u, 15);
  REQUIRE(plan.ok);
  REQUIRE(plan.size_bytes == (1u << 18));
}

TEST_CASE("PlanPrimaryRingBuffer accepts one that ends at the view's end",
          "[gpu]") {
  // 8 KiB, ending at 0x20000000.
  REQUIRE(PlanPrimaryRingBuffer(0x1FFFE000, 10).ok);
  // The whole view.
  REQUIRE(PlanPrimaryRingBuffer(0, 26).ok);
}

TEST_CASE("PlanPrimaryRingBuffer refuses one that runs past the view",
          "[gpu]") {
  // 8 KiB from 4 KiB before the end: the memset went 4 KiB past it.
  REQUIRE_FALSE(PlanPrimaryRingBuffer(0x1FFFF000, 10).ok);
  REQUIRE_FALSE(PlanPrimaryRingBuffer(0x1FFFE001, 10).ok);
  // More than the view holds: 2 GiB were zeroed.
  REQUIRE_FALSE(PlanPrimaryRingBuffer(0, 27).ok);
  REQUIRE_FALSE(PlanPrimaryRingBuffer(0, 28).ok);
}

TEST_CASE("PlanPrimaryRingBuffer refuses a log2 that overflows the shift",
          "[gpu]") {
  // 1 << (29 + 3) is 1 << 32: undefined, and 1 on x86.
  REQUIRE_FALSE(PlanPrimaryRingBuffer(0, 29).ok);
  REQUIRE_FALSE(PlanPrimaryRingBuffer(0, 32).ok);
  REQUIRE_FALSE(PlanPrimaryRingBuffer(0, 0xFFFFFFFDu).ok);  // a negative int
  REQUIRE_FALSE(PlanPrimaryRingBuffer(0, 0xFFFFFFFFu).ok);
}

}  // namespace
