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

namespace {

using namespace xe::kernel::util;

TEST_CASE("VdQueryVideoMode: tabela de modos largos do kernel 17559",
          "[video]") {
  REQUIRE(IsWideVideoMode(1280, 720));
  REQUIRE(IsWideVideoMode(1360, 768));
  REQUIRE(IsWideVideoMode(1920, 1080));
  REQUIRE_FALSE(IsWideVideoMode(1360, 720));
  REQUIRE_FALSE(IsWideVideoMode(640, 480));
  REQUIRE_FALSE(IsWideVideoMode(1024, 768));
}

TEST_CASE("VdQueryVideoMode: +0x20 e is_widescreen", "[video]") {
  REQUIRE(VideoModeWidescreenFlag(1280, 720) == 1);
  REQUIRE(VideoModeWidescreenFlag(1024, 768) == 3);
  REQUIRE(VideoModeWidescreenFlag(640, 480) == 3);
  // Modo largo é widescreen mesmo com a configuração desligada.
  REQUIRE(VideoModeIsWidescreen(false, 1280, 720));
  REQUIRE_FALSE(VideoModeIsWidescreen(false, 640, 480));
  REQUIRE(VideoModeIsWidescreen(true, 640, 480));
}

}  // namespace
