/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/gpu/shader_load_plan.h"

namespace {

using xe::gpu::IsPhysicalRangeInView;
using xe::gpu::IsValidImLoadImmediate;

TEST_CASE("IsValidImLoadImmediate accepts a consistent packet", "[gpu]") {
  // 2 dwords before the ucode, then 10 of it.
  REQUIRE(IsValidImLoadImmediate(0, 12, 10, 1024));  // vertex
  REQUIRE(IsValidImLoadImmediate(1, 12, 10, 40));    // pixel, to the ring's end
  REQUIRE(IsValidImLoadImmediate(0, 2, 0, 0));       // no ucode
}

TEST_CASE("IsValidImLoadImmediate refuses a size past the packet", "[gpu]") {
  // 0xFFFF dwords in a packet of 3: 256 KiB were read.
  REQUIRE_FALSE(IsValidImLoadImmediate(0, 3, 0xFFFF, 1u << 20));
  REQUIRE_FALSE(IsValidImLoadImmediate(0, 12, 11, 1024));
  // count - 2 wrapped around for a count of 1 and 0.
  REQUIRE_FALSE(IsValidImLoadImmediate(0, 1, 0, 1024));
  REQUIRE_FALSE(IsValidImLoadImmediate(0, 0, 0, 1024));
}

TEST_CASE("IsValidImLoadImmediate refuses ucode that crosses the ring's end",
          "[gpu]") {
  REQUIRE_FALSE(IsValidImLoadImmediate(0, 12, 10, 39));
}

TEST_CASE("IsValidImLoadImmediate refuses a shader type that isn't one",
          "[gpu]") {
  REQUIRE_FALSE(IsValidImLoadImmediate(2, 12, 10, 1024));
  REQUIRE_FALSE(IsValidImLoadImmediate(0xFFFFFFFFu, 12, 10, 1024));
}

TEST_CASE("IsPhysicalRangeInView keeps a read inside the view", "[gpu]") {
  REQUIRE(IsPhysicalRangeInView(0, 0xFFFF * 4));
  REQUIRE(IsPhysicalRangeInView(0x1FFFFFFC, 4));  // ends at the end
  REQUIRE_FALSE(IsPhysicalRangeInView(0x1FFFFFFC, 8));
  // 64 KiB from 0x100 before the end.
  REQUIRE_FALSE(IsPhysicalRangeInView(0x1FFFFF00, 0x10000));
  // The address is masked like TranslatePhysical does.
  REQUIRE(IsPhysicalRangeInView(0x20000100, 4));
  REQUIRE_FALSE(IsPhysicalRangeInView(0xA0000000u | 0x1FFFFFFC, 8));
}

}  // namespace
