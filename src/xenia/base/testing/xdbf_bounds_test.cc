/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/base/xdbf_bounds.h"

namespace xe {
namespace test {

// The sizes of the real structures: a 24 byte header, entries of 18 bytes and
// free spans of 8.
constexpr uint64_t kHeader = 24;
constexpr uint64_t kEntry = 18;
constexpr uint64_t kFree = 8;

TEST_CASE("XdbfTablesFit places the tables only if they are in the buffer",
          "[xdbf]") {
  uint64_t data_start = 0;

  SECTION("a valid file: the data starts after the header and both tables") {
    // 24 + 4 * 18 + 2 * 8 = 112.
    REQUIRE(XdbfTablesFit(1000, kHeader, kEntry, kFree, 4, 3, 2, 1,
                          &data_start));
    REQUIRE(data_start == 112);
  }

  SECTION("tables that end exactly at the end of the buffer fit") {
    REQUIRE(XdbfTablesFit(112, kHeader, kEntry, kFree, 4, 4, 2, 2,
                          &data_start));
    REQUIRE(data_start == 112);
  }

  SECTION("a truncated buffer: the tables run past its end") {
    REQUIRE_FALSE(XdbfTablesFit(111, kHeader, kEntry, kFree, 4, 3, 2, 1,
                                &data_start));
  }

  SECTION("huge counts do not wrap around in 32 bits") {
    // 0xFFFFFFFF entries of 18 bytes is about 77 GB. In 32 bits the product
    // wraps to a small number that would "fit".
    REQUIRE_FALSE(XdbfTablesFit(1000, kHeader, kEntry, kFree, 0xFFFFFFFFu, 1,
                                1, 1, &data_start));
    REQUIRE_FALSE(XdbfTablesFit(1000, kHeader, kEntry, kFree, 1, 1,
                                0xFFFFFFFFu, 1, &data_start));
    // 0x0E38E38F * 18 is 0x1_0000_0006 wrapped in 32 bits to 6.
    REQUIRE_FALSE(XdbfTablesFit(1000, kHeader, kEntry, kFree, 0x0E38E38Fu, 1,
                                1, 1, &data_start));
  }

  SECTION("more used slots than slots is refused") {
    REQUIRE_FALSE(XdbfTablesFit(1000, kHeader, kEntry, kFree, 4, 5, 2, 1,
                                &data_start));
    REQUIRE_FALSE(XdbfTablesFit(1000, kHeader, kEntry, kFree, 4, 3, 2, 3,
                                &data_start));
  }

  SECTION("data_start is left alone when the tables don't fit") {
    data_start = 12345;
    REQUIRE_FALSE(XdbfTablesFit(10, kHeader, kEntry, kFree, 4, 3, 2, 1,
                                &data_start));
    REQUIRE(data_start == 12345);
  }
}

TEST_CASE("XdbfRangeFits checks an entry's data against the buffer", "[xdbf]") {
  SECTION("data inside the buffer") {
    REQUIRE(XdbfRangeFits(112, 0, 100, 1000));
    REQUIRE(XdbfRangeFits(112, 500, 388, 1000));
  }

  SECTION("data that ends exactly at the end of the buffer") {
    REQUIRE(XdbfRangeFits(112, 888, 0, 1000));
    REQUIRE(XdbfRangeFits(112, 800, 88, 1000));
  }

  SECTION("data that runs one byte past the end") {
    REQUIRE_FALSE(XdbfRangeFits(112, 800, 89, 1000));
    REQUIRE_FALSE(XdbfRangeFits(112, 889, 0, 1000));
  }

  SECTION("an offset or size far past the buffer") {
    REQUIRE_FALSE(XdbfRangeFits(112, 0xFFFFFFFFu, 4, 1000));
    // A size of 4 GiB less one would be allocated as a vector and copied.
    REQUIRE_FALSE(XdbfRangeFits(112, 0, 0xFFFFFFFFu, 1000));
  }

  SECTION("offset plus size that wraps around in 32 bits") {
    // 0x80000000 + 0x80000010 is 0x10 in 32 bits, which would look like it
    // fits.
    REQUIRE_FALSE(XdbfRangeFits(112, 0x80000000u, 0x80000010u, 1000));
    REQUIRE_FALSE(XdbfRangeFits(0, 0xFFFFFFF0u, 0x20u, 1000));
  }

  SECTION("a data start that is itself past the buffer") {
    REQUIRE_FALSE(XdbfRangeFits(2000, 0, 0, 1000));
  }
}

}  // namespace test
}  // namespace xe
