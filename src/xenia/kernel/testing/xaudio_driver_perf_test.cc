/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <cstdint>
#include <cstring>

#include "xenia/kernel/util/xaudio_driver_perf.h"

namespace {

TEST_CASE("XAudioQueryDriverPerformance: zera 48 bytes e grava a frequência",
          "[xaudio]") {
  uint8_t buf[64];
  std::memset(buf, 0xFF, sizeof(buf));
  xe::kernel::util::FillXAudioDriverPerformance(buf, 50000000);
  const uint8_t freq[8] = {0, 0, 0, 0, 0x02, 0xFA, 0xF0, 0x80};
  for (int i = 0; i < 48; ++i) {
    REQUIRE(buf[i] == ((i >= 32 && i < 40) ? freq[i - 32] : 0));
  }
  for (int i = 48; i < 64; ++i) REQUIRE(buf[i] == 0xFF);
}

}  // namespace
