/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/seh_unwind.h"

namespace {

using namespace xe::kernel::util::seh;

TEST_CASE("RtlUnwind: flags iniciais", "[seh]") {
  REQUIRE(InitialUnwindFlags(0x70001000) == kFlagUnwinding);
  REQUIRE(InitialUnwindFlags(0) == (kFlagUnwinding | kFlagExitUnwind));
}

TEST_CASE("RtlUnwind: validação do frame", "[seh]") {
  REQUIRE(CheckUnwoundFrame(0x7000, 0x6000, 0x8000, 0) == FrameCheck::kOk);
  REQUIRE(CheckUnwoundFrame(0x5FF8, 0x6000, 0x8000, 0) ==
          FrameCheck::kBadStack);
  REQUIRE(CheckUnwoundFrame(0x8008, 0x6000, 0x8000, 0) ==
          FrameCheck::kBadStack);
  REQUIRE(CheckUnwoundFrame(0x7004, 0x6000, 0x8000, 0) ==
          FrameCheck::kBadStack);  // desalinhado
  // passou do alvo: o frame fica acima do TargetFrame
  REQUIRE(CheckUnwoundFrame(0x7100, 0x6000, 0x8000, 0x7000) ==
          FrameCheck::kBadStack);
  REQUIRE(CheckUnwoundFrame(0x7000, 0x6000, 0x8000, 0x7000) == FrameCheck::kOk);
}

TEST_CASE("RtlUnwind: handler e disposição", "[seh]") {
  REQUIRE(FunctionHasHandler(0xC0000010, true));
  REQUIRE_FALSE(FunctionHasHandler(0x40000010, true));
  REQUIRE_FALSE(FunctionHasHandler(0xC0000010, false));
  REQUIRE(ClassifyUnwindDisposition(1) == HandlerOutcome::kContinueSearch);
  REQUIRE(ClassifyUnwindDisposition(3) == HandlerOutcome::kCollidedUnwind);
  REQUIRE(ClassifyUnwindDisposition(0) == HandlerOutcome::kInvalidDisposition);
  REQUIRE(ClassifyUnwindDisposition(2) == HandlerOutcome::kInvalidDisposition);
}

TEST_CASE("RtlUnwind: chegou ao alvo", "[seh]") {
  REQUIRE(UnwindReachedTarget(0x7000, 0x7000));
  REQUIRE_FALSE(UnwindReachedTarget(0x6000, 0x7000));
  REQUIRE_FALSE(UnwindReachedTarget(0x6000, 0));  // sem alvo: desenrola tudo
}

}  // namespace
