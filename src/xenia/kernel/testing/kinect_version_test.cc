/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/kinect_version.h"

namespace {

using namespace xe::kernel::util::kinect_version;

TEST_CASE("Kinect version: BCD as 0x8014CCBC", "[kinectversion]") {
  REQUIRE(Bcd(0x00) == 0);
  REQUIRE(Bcd(0x09) == 9);
  REQUIRE(Bcd(0x10) == 10);
  REQUIRE(Bcd(0x59) == 59);
  // Not checked for valid digits.
  REQUIRE(Bcd(0x1F) == 25);
}

TEST_CASE("Kinect version: PsCam code 13 from a Kinect 1473's reply",
          "[kinectversion]") {
  const auto out = PsCamVersionReply(DefaultFirmwareVersion());
  REQUIRE(out[0] == 5);     // +4: major (byte 1)
  REQUIRE(out[1] == 1);     // +5: minor (byte 0)
  REQUIRE(out[2] == 0x00);  // +6: build 4, big-endian
  REQUIRE(out[3] == 0x04);
  REQUIRE(out[4] == 0x00);  // +8: u32 +4, big-endian
  REQUIRE(out[5] == 0x21);
  REQUIRE(out[6] == 0x20);
  REQUIRE(out[7] == 0x20);
  REQUIRE(out[8] == 0x02);  // +12: u16 +8 = 0x205
  REQUIRE(out[9] == 0x05);
  REQUIRE(out[10] == 0);    // +14: never written
  REQUIRE(out[11] == 0);
  REQUIRE(out[12] == 2);    // +16: BCD 0x02
  REQUIRE(out[13] == 1);    // +17: BCD 0x01
  // +18: 0x0810 -> 8 * 100 + 10.
  REQUIRE(uint32_t(out[14] << 8 | out[15]) == 810);
  REQUIRE(uint32_t(out[16] << 8 | out[17]) == 0);
}

TEST_CASE("Kinect version: the 0x201 threshold", "[kinectversion]") {
  REQUIRE(VersionU16(DefaultFirmwareVersion(), 8) >= 0x201);
}

}  // namespace
