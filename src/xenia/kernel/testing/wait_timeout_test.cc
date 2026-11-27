/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/wait_timeout.h"

namespace {

using namespace xe::kernel::util;

constexpr uint64_t kNow = 0x01DB000000000000ull;  // um FILETIME qualquer

TEST_CASE("Espera: relativo vira milissegundos", "[wait]") {
  REQUIRE(WaitTimeoutToMs(-10000000, kNow) == 1000);
  REQUIRE(WaitTimeoutToMs(-10000, kNow) == 1);
  REQUIRE(WaitTimeoutToMs(-9999, kNow) == 0);
  REQUIRE(WaitTimeoutToMs(0, kNow) == 0);
}

TEST_CASE("Espera: absoluto conta a partir de agora", "[wait]") {
  const int64_t in_two_seconds = static_cast<int64_t>(kNow + 20000000);
  REQUIRE(WaitTimeoutToMs(in_two_seconds, kNow) == 2000);
  // Um pedaço de milissegundo arredonda para cima.
  REQUIRE(WaitTimeoutToMs(static_cast<int64_t>(kNow + 1), kNow) == 1);
  // Já passou: não espera.
  REQUIRE(WaitTimeoutToMs(static_cast<int64_t>(kNow - 1), kNow) == 0);
  REQUIRE(WaitTimeoutToMs(static_cast<int64_t>(kNow), kNow) == 0);
}

TEST_CASE("Espera: INFINITE do xam e valores enormes", "[wait]") {
  const int64_t infinite = static_cast<int64_t>(0x8000000000000000ull);
  REQUIRE(WaitTimeoutToMs(infinite, kNow) == kWaitTimeoutMaxMs);
  REQUIRE(WaitTimeoutToMs(INT64_MAX, kNow) == kWaitTimeoutMaxMs);
}

TEST_CASE("Espera: milissegundos do Win32 viram relativo", "[wait]") {
  REQUIRE(MillisecondsToWaitTicks(0) == 0);
  REQUIRE(MillisecondsToWaitTicks(1000) == -10000000);
  REQUIRE(MillisecondsToWaitTicks(0xFFFFFFFE) ==
          -10000 * static_cast<int64_t>(0xFFFFFFFE));
}

}  // namespace
