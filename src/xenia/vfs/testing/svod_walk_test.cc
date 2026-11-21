/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <cstdint>

#include "third_party/catch/include/catch.hpp"

#include "xenia/vfs/svod_walk.h"

namespace xe::vfs::test {

TEST_CASE("SvodTrueBlock counts from the first data block", "[svod]") {
  uint64_t block = 0;
  REQUIRE(SvodTrueBlock(10, 0, false, &block));
  REQUIRE(block == 10);
  // The start is counted in pairs of blocks.
  REQUIRE(SvodTrueBlock(10, 3, false, &block));
  REQUIRE(block == 4);
  REQUIRE(SvodTrueBlock(6, 3, false, &block));
  REQUIRE(block == 0);
}

TEST_CASE("SvodTrueBlock refuses a block before the start", "[svod]") {
  uint64_t block = 12345;
  // Block 0 of an image whose data starts at 1: -2, which wrapped around.
  REQUIRE_FALSE(SvodTrueBlock(0, 1, false, &block));
  REQUIRE_FALSE(SvodTrueBlock(5, 3, false, &block));
  REQUIRE(block == 12345);  // untouched
}

TEST_CASE("SvodTrueBlock adds the EGDF two blocks to the block", "[svod]") {
  uint64_t block = 0;
  REQUIRE(SvodTrueBlock(4, 3, true, &block));  // 4 + 2 - 6
  REQUIRE(block == 0);
  // The two blocks of shift let the two before the start through, as before:
  // 4 + 2 - 6 is where a subtraction that wrapped and then had 2 added gave
  // the same 0.
  REQUIRE(SvodTrueBlock(5, 3, true, &block));
  REQUIRE(block == 1);
  // One more block back is before the start with the shift too.
  REQUIRE_FALSE(SvodTrueBlock(3, 3, true, &block));
  REQUIRE_FALSE(SvodTrueBlock(0, 4, true, &block));
}

TEST_CASE("SvodTrueBlock does not wrap on big numbers", "[svod]") {
  uint64_t block = 0;
  REQUIRE(SvodTrueBlock(0xFFFFFFFFull, 0, true, &block));
  REQUIRE(block == 0x100000001ull);
  REQUIRE_FALSE(SvodTrueBlock(0, 0xFFFFFFull, false, &block));
}

}  // namespace xe::vfs::test
