/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/xvoiced_active.h"

namespace {

using xe::kernel::util::XVoicedIsActiveProcess;

TEST_CASE("XamVoiceIsActiveProcess: título sem party é ativo", "[voice]") {
  REQUIRE(XVoicedIsActiveProcess(1, false));
}

TEST_CASE("XamVoiceIsActiveProcess: party inverte; sistema é o oposto",
          "[voice]") {
  REQUIRE_FALSE(XVoicedIsActiveProcess(1, true));
  REQUIRE(XVoicedIsActiveProcess(2, true));
  REQUIRE_FALSE(XVoicedIsActiveProcess(2, false));
  REQUIRE(XVoicedIsActiveProcess(0, true));
}

TEST_CASE("XamVoiceCreate: slot por usuário e tipo de processo", "[voice]") {
  using xe::kernel::util::VoiceSlotIndex;
  REQUIRE(VoiceSlotIndex(0, 1) == 0);
  REQUIRE(VoiceSlotIndex(3, 1) == 3);
  REQUIRE(VoiceSlotIndex(0, 2) == 4);
  REQUIRE(VoiceSlotIndex(3, 0) == 7);
}

}  // namespace
