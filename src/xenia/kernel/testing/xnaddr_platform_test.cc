/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <cstdint>
#include <cstring>

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/xnaddr_platform.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XNetPlatformFromXnAddr takes the byte at +0x20", "[net]") {
  uint8_t xnaddr[kXnAddrSize] = {};
  xnaddr[kXnAddrEnetOffset + 3] = 0x42;  // some ethernet address
  xnaddr[kXnAddrPlatformOffset] = 0x07;
  uint32_t platform = 0xDEADBEEF;
  REQUIRE(XNetPlatformFromXnAddr(xnaddr, &platform) == 0);
  REQUIRE(platform == 7);
}

TEST_CASE("XNetPlatformFromXnAddr refuses an XNADDR with no ethernet address",
          "[net]") {
  uint8_t xnaddr[kXnAddrSize] = {};
  xnaddr[kXnAddrPlatformOffset] = 0x07;  // set, but there is no enet
  uint32_t platform = 0xDEADBEEF;
  REQUIRE(XNetPlatformFromXnAddr(xnaddr, &platform) == kWsaEInval);
  // The output is 0, written before the check.
  REQUIRE(platform == 0);
}

TEST_CASE("XNetPlatformFromXnAddr looks at all six bytes of the enet",
          "[net]") {
  for (size_t i = 0; i < 6; ++i) {
    uint8_t xnaddr[kXnAddrSize] = {};
    xnaddr[kXnAddrEnetOffset + i] = 1;
    uint32_t platform = 5;
    REQUIRE(XNetPlatformFromXnAddr(xnaddr, &platform) == 0);
  }
  // The byte before and the byte after are not the enet.
  uint8_t before[kXnAddrSize] = {};
  before[kXnAddrEnetOffset - 1] = 1;
  uint8_t after[kXnAddrSize] = {};
  after[kXnAddrEnetOffset + 6] = 1;
  uint32_t platform = 0;
  REQUIRE(XNetPlatformFromXnAddr(before, &platform) == kWsaEInval);
  REQUIRE(XNetPlatformFromXnAddr(after, &platform) == kWsaEInval);
}

TEST_CASE("The XNADDR offsets are inside its size", "[net]") {
  REQUIRE(kXnAddrEnetOffset + 6 <= kXnAddrSize);
  REQUIRE(kXnAddrPlatformOffset < kXnAddrSize);
}

}  // namespace
