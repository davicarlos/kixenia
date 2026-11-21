/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/vfs/gdfx_walk.h"

namespace xe::vfs::test {

TEST_CASE("GdfxEntryHeaderFits keeps the header inside the directory",
          "[gdfx]") {
  // A directory of one sector.
  REQUIRE(GdfxEntryHeaderFits(0, 2048));
  // 508 * 4 + 14 = 2046, 509 * 4 + 14 = 2050.
  REQUIRE(GdfxEntryHeaderFits(508, 2048));
  REQUIRE_FALSE(GdfxEntryHeaderFits(509, 2048));
}

TEST_CASE("GdfxEntryHeaderFits refuses an entry past the directory", "[gdfx]") {
  // Ordinal 0x7FFF was read from a 64 byte buffer.
  REQUIRE_FALSE(GdfxEntryHeaderFits(0x7FFF, 64));
  REQUIRE_FALSE(GdfxEntryHeaderFits(0, 13));
  REQUIRE(GdfxEntryHeaderFits(0, 14));
  // 32 bit arithmetic on the ordinal would wrap.
  REQUIRE_FALSE(GdfxEntryHeaderFits(0xFFFFFFFFu, 2048));
}

TEST_CASE("GdfxEntryNameFits counts the name", "[gdfx]") {
  REQUIRE(GdfxEntryNameFits(0, 255, 2048));
  // The header ends at 14, a name of 255 bytes at 269.
  REQUIRE_FALSE(GdfxEntryNameFits(0, 255, 268));
  REQUIRE(GdfxEntryNameFits(0, 255, 269));
  REQUIRE_FALSE(GdfxEntryNameFits(500, 255, 2048));
}

TEST_CASE("GdfxExtentFits compares the end, not the start", "[gdfx]") {
  constexpr size_t kSector = 2048;
  // Image of 10 sectors, no game offset.
  REQUIRE(GdfxExtentFits(0, 9, 2048, 10 * kSector, kSector));
  REQUIRE_FALSE(GdfxExtentFits(0, 9, 2049, 10 * kSector, kSector));
  // Starts inside the image, 8 bytes from its end, and runs past it.
  REQUIRE_FALSE(GdfxExtentFits(0, 9, 4096, 10 * kSector, kSector));
  REQUIRE(GdfxExtentFits(0, 0, 0, 0, kSector));
  // sector * 2048 wraps in 32 bits.
  REQUIRE_FALSE(GdfxExtentFits(0, 0x00200000u, 1, 1u << 20, kSector));
  REQUIRE_FALSE(GdfxExtentFits(0, 0xFFFFFFFFu, 0xFFFFFFFFu, 1u << 30, kSector));
}

TEST_CASE("The depth limit lets through a balanced tree of a big disc",
          "[gdfx]") {
  // 2^30 entries in a balanced tree are 30 deep, much under the limit.
  REQUIRE(kGdfxMaxWalkDepth > 64);
}

}  // namespace xe::vfs::test
