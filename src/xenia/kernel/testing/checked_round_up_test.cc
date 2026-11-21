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

#include "xenia/base/math.h"
#include "xenia/kernel/util/checked_round_up.h"

namespace {

using xe::kernel::util::RoundUpChecked;

TEST_CASE("RoundUpChecked rounds like xe::round_up when it fits", "[memory]") {
  uint32_t out = 0;
  REQUIRE(RoundUpChecked(1, 0x1000, &out));
  REQUIRE(out == 0x1000);
  REQUIRE(RoundUpChecked(0x1000, 0x1000, &out));
  REQUIRE(out == 0x1000);
  REQUIRE(RoundUpChecked(0x1001, 0x1000, &out));
  REQUIRE(out == 0x2000);
  // The same as what it replaces, over a range of values.
  for (uint32_t v : {1u, 0xFFFu, 0x1001u, 0x10000u, 0x7FFFFFFFu, 0xFFFFF000u}) {
    REQUIRE(RoundUpChecked(v, 0x1000, &out));
    REQUIRE(out == xe::round_up(v, uint32_t(0x1000)));
  }
}

TEST_CASE("RoundUpChecked refuses what xe::round_up wrapped to 0", "[memory]") {
  uint32_t out = 0xDEADBEEF;
  // 0xFFFFF001 rounds to 2^32.
  REQUIRE_FALSE(RoundUpChecked(0xFFFFF001u, 0x1000, &out));
  REQUIRE_FALSE(RoundUpChecked(0xFFFFFFFFu, 0x1000, &out));
  REQUIRE_FALSE(RoundUpChecked(0xFFFF0001u, 0x10000, &out));
  REQUIRE(out == 0xDEADBEEF);
  // And what xe::round_up gave for them: 0.
  REQUIRE(xe::round_up(0xFFFFF001u, uint32_t(0x1000)) == 0);
}

TEST_CASE("RoundUpChecked keeps 0 as one multiple, or as 0", "[memory]") {
  uint32_t out = 99;
  REQUIRE(RoundUpChecked(0, 0x1000, &out));
  REQUIRE(out == 0x1000);
  REQUIRE(RoundUpChecked(0, 0x1000, &out, false));
  REQUIRE(out == 0);
}

TEST_CASE("RoundUpChecked refuses a multiple of 0", "[memory]") {
  uint32_t out = 0;
  REQUIRE_FALSE(RoundUpChecked(5, 0, &out));
}

TEST_CASE("RoundUpChecked takes the largest value that fits", "[memory]") {
  uint32_t out = 0;
  REQUIRE(RoundUpChecked(0xFFFFF000u, 0x1000, &out));
  REQUIRE(out == 0xFFFFF000u);
  REQUIRE(RoundUpChecked(0xFFFFFFFFu, 1, &out));
  REQUIRE(out == 0xFFFFFFFFu);
}

}  // namespace
