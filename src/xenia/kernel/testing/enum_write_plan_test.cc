/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/enum_write_plan.h"

namespace {

using xe::kernel::util::ItemsWithStringsInside;
using xe::kernel::util::PlanEnumWrite;

TEST_CASE("PlanEnumWrite writes only the items the buffer holds", "[enum]") {
  // 10 left, 5 asked for, 0x100 each, room for 3: the old code wrote 5.
  auto plan = PlanEnumWrite(10, 5, 0x100, 0x300);
  REQUIRE(plan.ok);
  REQUIRE(plan.count == 3);
}

TEST_CASE("PlanEnumWrite fails when not even one item fits", "[enum]") {
  REQUIRE_FALSE(PlanEnumWrite(10, 5, 0x100, 0xFF).ok);
  REQUIRE_FALSE(PlanEnumWrite(10, 5, 0x100, 0).ok);
  REQUIRE_FALSE(PlanEnumWrite(10, 5, 0, 0x1000).ok);
}

TEST_CASE("PlanEnumWrite gives what was asked when there is room", "[enum]") {
  REQUIRE(PlanEnumWrite(10, 5, 0x100, 5 * 0x100).count == 5);
  REQUIRE(PlanEnumWrite(10, 5, 0x100, 0xFFFFFFFFu).count == 5);
  REQUIRE(PlanEnumWrite(2, 5, 0x100, 0x10000).count == 2);
  REQUIRE(PlanEnumWrite(0, 5, 0x100, 0x10000).count == 0);
}

TEST_CASE("PlanEnumWrite never plans past the buffer", "[enum]") {
  for (uint32_t buffer : {0x100u, 0x1FFu, 0x300u, 0x500u, 0x10000u}) {
    const auto plan = PlanEnumWrite(10, 5, 0x100, buffer);
    if (plan.ok) {
      REQUIRE(plan.count * 0x100 <= buffer);
      REQUIRE(plan.count <= 5);
    }
  }
}

TEST_CASE("ItemsWithStringsInside counts the strings after the array",
          "[enum]") {
  // The strings start after the array of the items asked for, 5 * 0x40.
  const size_t offset = 5 * 0x40;
  REQUIRE(ItemsWithStringsInside(offset + 5 * 464, offset, 464) == 5);
  REQUIRE(ItemsWithStringsInside(offset + 2 * 464 + 463, offset, 464) == 2);
  // A buffer that ends before the strings do.
  REQUIRE(ItemsWithStringsInside(offset, offset, 464) == 0);
  REQUIRE(ItemsWithStringsInside(offset - 1, offset, 464) == 0);
  // No strings: any number.
  REQUIRE(ItemsWithStringsInside(0, offset, 0) == SIZE_MAX);
}

}  // namespace
