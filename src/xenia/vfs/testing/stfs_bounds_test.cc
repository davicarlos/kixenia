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

#include "xenia/vfs/stfs_bounds.h"

namespace xe::vfs::test {

TEST_CASE("StfsRangeInside accepts what is inside the file", "[stfs]") {
  REQUIRE(StfsRangeInside(0, 4096, 8192));
  REQUIRE(StfsRangeInside(4096, 4096, 8192));  // ends exactly at the end
  REQUIRE(StfsRangeInside(8192, 0, 8192));     // nothing, at the end
  REQUIRE(StfsRangeInside(0, 0, 0));
}

TEST_CASE("StfsRangeInside refuses what runs past the file", "[stfs]") {
  REQUIRE_FALSE(StfsRangeInside(4097, 4096, 8192));
  REQUIRE_FALSE(StfsRangeInside(8192, 1, 8192));
  REQUIRE_FALSE(StfsRangeInside(9000, 0, 8192));
  REQUIRE_FALSE(StfsRangeInside(0, 1, 0));
  // A block number of 0xFFFFFE puts the offset far past a small file.
  REQUIRE_FALSE(StfsRangeInside(uint64_t(0xFFFFFE) << 12, 4096, 1 << 20));
}

TEST_CASE("StfsRangeInside doesn't wrap around", "[stfs]") {
  // offset + length wraps to 3 here, which is under the size.
  REQUIRE_FALSE(StfsRangeInside(UINT64_MAX - 3, 7, 4096));
  REQUIRE_FALSE(StfsRangeInside(UINT64_MAX - 3, 4096, 8192));
}

}  // namespace xe::vfs::test
