/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/xaudio_change_mask.h"

namespace {

using xe::kernel::util::VoiceCategoryChangeMask;

TEST_CASE("XAudio: máscara de mudança lê e zera (kernel 1888)", "[xaudio]") {
  VoiceCategoryChangeMask m;
  uint32_t out = 0xFFFFFFFF;
  REQUIRE(m.Take(0, &out));
  REQUIRE(out == 0);
  REQUIRE(m.Mark(5));
  REQUIRE(m.Take(0, &out));
  REQUIRE(out == 0x20);
  REQUIRE(m.Take(0, &out));
  REQUIRE(out == 0);
  // O Take de um cliente não zera os outros; o OR acumula.
  REQUIRE(m.Mark(0));
  REQUIRE(m.Take(1, &out));
  REQUIRE(out == 0x21);
  REQUIRE(m.Take(2, &out));
  REQUIRE(out == 0x21);
  REQUIRE(m.Take(0, &out));
  REQUIRE(out == 0x1);
}

TEST_CASE("XAudio: máscara de mudança rejeita índices", "[xaudio]") {
  VoiceCategoryChangeMask m;
  uint32_t out = 123;
  REQUIRE_FALSE(m.Take(8, &out));
  REQUIRE(out == 123);
  REQUIRE_FALSE(m.Mark(32));
  REQUIRE(m.Take(0, &out));
  REQUIRE(out == 0);
}

}  // namespace
