/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/feature_enabled.h"
#include "xenia/kernel/util/remove_io_completion.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XamFeatureEnabled: features 1 a 32 e 39 ligadas", "[feature]") {
  for (uint32_t n = 1; n <= 32; ++n) {
    REQUIRE(FeatureEnabled(n) == 1);
  }
  REQUIRE(FeatureEnabled(39) == 1);
  REQUIRE(FeatureEnabled(0) == 0);
  REQUIRE(FeatureEnabled(33) == 0);
  REQUIRE(FeatureEnabled(38) == 0);
  REQUIRE(FeatureEnabled(40) == 0);
}

TEST_CASE("XamFeatureEnabled: numeros grandes nao derrubam", "[feature]") {
  REQUIRE(FeatureEnabled(64) == 0);
  REQUIRE(FeatureEnabled(65) == 0);
  REQUIRE(FeatureEnabled(128) == 0);
  // sld usa so 7 bits: 129 volta para o bit 0.
  REQUIRE(FeatureEnabled(129) == 1);
  REQUIRE(FeatureEnabled(0xFFFFFFFF) == 0);
}

TEST_CASE("NtRemoveIoCompletion: timeout relativo fica negativo", "[iocp]") {
  const int64_t one_second = -10000000;
  REQUIRE(RemoveIoCompletionWaitTicks(&one_second) == -10000000);
  const int64_t poll = 0;
  REQUIRE(RemoveIoCompletionWaitTicks(&poll) == 0);
  REQUIRE(RemoveIoCompletionWaitTicks(nullptr) ==
          std::numeric_limits<int64_t>::min());
}

}  // namespace
