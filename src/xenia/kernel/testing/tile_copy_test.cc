/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/tile_copy.h"

namespace {

using xe::kernel::util::PlanTileCopy;

TEST_CASE("PlanTileCopy doesn't copy a tile into a buffer too small for it",
          "[tile]") {
  // A 16 KiB icon in a 1 KiB buffer was copied whole.
  const auto plan = PlanTileCopy(0x4000, 0x400);
  REQUIRE_FALSE(plan.fits);
  REQUIRE(plan.copy_bytes == 0);
  REQUIRE(plan.size_out == 0x4000);  // the size needed
}

TEST_CASE("PlanTileCopy copies the tile when the buffer holds it", "[tile]") {
  auto plan = PlanTileCopy(0x4000, 0x4000);
  REQUIRE(plan.fits);
  REQUIRE(plan.copy_bytes == 0x4000);
  REQUIRE(plan.size_out == 0x4000);

  plan = PlanTileCopy(0x4000, 0x100000);
  REQUIRE(plan.fits);
  REQUIRE(plan.copy_bytes == 0x4000);

  plan = PlanTileCopy(0x4000, 0xFFFFFFFFu);
  REQUIRE(plan.copy_bytes == 0x4000);
}

TEST_CASE("PlanTileCopy with no capacity or no tile", "[tile]") {
  // A size query: nothing to copy, the size is given.
  auto plan = PlanTileCopy(0x4000, 0);
  REQUIRE_FALSE(plan.fits);
  REQUIRE(plan.copy_bytes == 0);
  REQUIRE(plan.size_out == 0x4000);

  plan = PlanTileCopy(0, 0);
  REQUIRE(plan.fits);
  REQUIRE(plan.copy_bytes == 0);
}

TEST_CASE("PlanTileCopy never copies past the buffer or the tile", "[tile]") {
  for (size_t tile : {size_t(0), size_t(1), size_t(0x400), size_t(0x4000)}) {
    for (uint32_t capacity :
         {0u, 1u, 0x3FFu, 0x400u, 0x401u, 0x4000u, 0xFFFFFFFFu}) {
      const auto plan = PlanTileCopy(tile, capacity);
      REQUIRE(plan.copy_bytes <= capacity);
      REQUIRE(plan.copy_bytes <= tile);
    }
  }
}

}  // namespace
