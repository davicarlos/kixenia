/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/overlapped_result.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XamGetOverlappedResult: concluído vai direto ao fim", "[ovres]") {
  REQUIRE(OverlappedResultStep(0, false, 0) == OverlappedStep::kFinish);
  REQUIRE(OverlappedResultStep(1627, true, 0x10) == OverlappedStep::kFinish);
}

TEST_CASE("XamGetOverlappedResult: pendente sem esperar dá 996", "[ovres]") {
  REQUIRE(OverlappedResultStep(997, false, 0x10) ==
          OverlappedStep::kIncomplete);
  REQUIRE(OverlappedResultStep(997, true, 0) == OverlappedStep::kIncomplete);
}

TEST_CASE("XamGetOverlappedResult: pendente com evento espera", "[ovres]") {
  REQUIRE(OverlappedResultStep(997, true, 0x10) == OverlappedStep::kWait);
  REQUIRE(OverlappedWaitSucceeded(0));
  REQUIRE(OverlappedWaitSucceeded(0x101));
  REQUIRE_FALSE(OverlappedWaitSucceeded(0xC0000008));
}

}  // namespace
