/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/console_game_region.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("ExConsoleGameRegion: u16 big-endian seguido de zeros", "[region]") {
  uint8_t storage[4] = {0xAA, 0xAA, 0xAA, 0xAA};
  WriteConsoleGameRegion(storage, 0x02FE);
  REQUIRE(storage[0] == 0x02);
  REQUIRE(storage[1] == 0xFE);
  REQUIRE(storage[2] == 0);
  REQUIRE(storage[3] == 0);
}

TEST_CASE("ExConsoleGameRegion: padrão é todas as regiões", "[region]") {
  uint8_t storage[4] = {};
  WriteConsoleGameRegion(storage, kConsoleGameRegionAll);
  REQUIRE(storage[0] == 0xFF);
  REQUIRE(storage[1] == 0xFF);
  REQUIRE(storage[2] == 0);
  REQUIRE(storage[3] == 0);
}

}  // namespace
