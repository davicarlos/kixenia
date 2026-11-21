/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/cpu/ppc/ppc_mtfsf_mask.h"
#include "xenia/hid/deadzone.h"

namespace xe {
namespace test {

TEST_CASE("mtfsf FM expands to the FPSCR nibble it selects", "[cpu]") {
  using cpu::ppc::ExpandMtfsfMask;

  SECTION("all fields and none") {
    REQUIRE(ExpandMtfsfMask(0xFF) == 0xFFFFFFFFu);
    REQUIRE(ExpandMtfsfMask(0x00) == 0x00000000u);
  }

  SECTION("FM 1, the usual way to set the rounding mode, is the lowest nibble") {
    // The rounding mode is FPSCR bits 30 and 31, the two lowest bits. It used
    // to select the highest nibble (FX, FEX, VX, OX) instead.
    REQUIRE(ExpandMtfsfMask(0x01) == 0x0000000Fu);
    REQUIRE((ExpandMtfsfMask(0x01) & 0x7u) == 0x7u);
  }

  SECTION("FM 0x80 is the highest nibble") {
    REQUIRE(ExpandMtfsfMask(0x80) == 0xF0000000u);
    REQUIRE((ExpandMtfsfMask(0x80) & 0x7u) == 0u);
  }

  SECTION("each bit selects one nibble, in order") {
    for (int j = 0; j < 8; ++j) {
      REQUIRE(ExpandMtfsfMask(1u << j) == (0xFu << (4 * j)));
    }
  }

  SECTION("fields combine") {
    REQUIRE(ExpandMtfsfMask(0x81) == 0xF000000Fu);
    // Bits 2 to 5 select the nibbles at shifts 8, 12, 16 and 20.
    REQUIRE(ExpandMtfsfMask(0x3C) == 0x00FFFF00u);
  }
}

TEST_CASE("The stick dead zone is the same in every direction", "[hid]") {
  using hid::IsInsideDeadzone;

  SECTION("a positive threshold (stick up and to the right)") {
    REQUIRE(IsInsideDeadzone(0, 1000.0));
    REQUIRE(IsInsideDeadzone(999, 1000.0));
    REQUIRE(IsInsideDeadzone(-999, 1000.0));
    REQUIRE_FALSE(IsInsideDeadzone(1000, 1000.0));
    REQUIRE_FALSE(IsInsideDeadzone(-1000, 1000.0));
  }

  SECTION("a negative threshold (stick down or to the left)") {
    // sin or cos of the angle is negative there. The old test, value >
    // -threshold && value < threshold, was false for every value.
    REQUIRE(IsInsideDeadzone(0, -1000.0));
    REQUIRE(IsInsideDeadzone(999, -1000.0));
    REQUIRE(IsInsideDeadzone(-999, -1000.0));
    REQUIRE_FALSE(IsInsideDeadzone(1500, -1000.0));
    REQUIRE_FALSE(IsInsideDeadzone(-1500, -1000.0));
  }

  SECTION("the result does not depend on the sign of the threshold") {
    for (int value : {-32768, -5000, -1000, -1, 0, 1, 1000, 5000, 32767}) {
      REQUIRE(IsInsideDeadzone(static_cast<int16_t>(value), 2500.0) ==
              IsInsideDeadzone(static_cast<int16_t>(value), -2500.0));
    }
  }

  SECTION("a zero-sized zone catches nothing") {
    REQUIRE_FALSE(IsInsideDeadzone(0, 0.0));
    REQUIRE_FALSE(IsInsideDeadzone(100, 0.0));
  }
}

}  // namespace test
}  // namespace xe
