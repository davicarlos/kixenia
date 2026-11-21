/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/video_flags.h"

namespace {

using xe::kernel::util::ComputeVideoFlags;

TEST_CASE("VdQueryVideoFlags: limiares do kernel 1888", "[video]") {
  // O emulador antigo usava 1280 para o bit 2; o kernel usa 1024.
  REQUIRE(ComputeVideoFlags(true, 0, 1024, false) == 2);
  REQUIRE(ComputeVideoFlags(true, 0, 1023, false) == 0);
  REQUIRE(ComputeVideoFlags(true, 0, 1920, false) == 6);
  REQUIRE(ComputeVideoFlags(true, 0x00010000, 1280, true) == 3);
}

TEST_CASE("VdQueryVideoFlags: bits da configuração do usuário", "[video]") {
  REQUIRE(ComputeVideoFlags(true, 0x00200000, 640, false) == 0);  // 0x20 limpo
  REQUIRE(ComputeVideoFlags(true, 0x00400000, 640, false) == 0x40);
  REQUIRE(ComputeVideoFlags(false, 0xFFFFFFFFu, 1920, false) == 6);
}

}  // namespace
