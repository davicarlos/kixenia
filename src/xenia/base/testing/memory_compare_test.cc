/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/memory_compare.h"

namespace xe {
namespace test {

TEST_CASE("RtlCompareMemory counts the bytes before the first difference",
          "[kernel]") {
  using kernel::util::CompareMemoryPrefix;

  const uint8_t abcd[] = {'a', 'b', 'c', 'd'};
  const uint8_t abxd[] = {'a', 'b', 'X', 'd'};
  const uint8_t xbcd[] = {'X', 'b', 'c', 'd'};
  const uint8_t abcx[] = {'a', 'b', 'c', 'X'};

  SECTION("equal buffers match for the whole length") {
    REQUIRE(CompareMemoryPrefix(abcd, abcd, 4) == 4);
    const uint8_t same[] = {'a', 'b', 'c', 'd'};
    REQUIRE(CompareMemoryPrefix(abcd, same, 4) == 4);
  }

  SECTION("a difference in the middle stops the count") {
    // The last byte is equal, and used to be counted too, which gave 3.
    REQUIRE(CompareMemoryPrefix(abcd, abxd, 4) == 2);
  }

  SECTION("a difference in the first byte gives 0") {
    // Three of the four bytes are equal, and used to give 3.
    REQUIRE(CompareMemoryPrefix(abcd, xbcd, 4) == 0);
  }

  SECTION("a difference in the last byte gives length - 1") {
    REQUIRE(CompareMemoryPrefix(abcd, abcx, 4) == 3);
  }

  SECTION("only the bytes within the length are looked at") {
    REQUIRE(CompareMemoryPrefix(abcd, abxd, 2) == 2);
    REQUIRE(CompareMemoryPrefix(abcd, abxd, 3) == 2);
  }

  SECTION("a length of 0 matches nothing") {
    REQUIRE(CompareMemoryPrefix(abcd, xbcd, 0) == 0);
  }
}

}  // namespace test
}  // namespace xe
