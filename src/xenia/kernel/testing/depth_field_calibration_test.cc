/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/depth_field_calibration.h"

namespace {

using namespace xe::kernel::util;

DepthFieldCalibration Make(float scale, float offset, uint8_t fill) {
  DepthFieldCalibration c;
  c.fill(fill);
  xe::store_and_swap<float>(c.data(), scale);
  xe::store_and_swap<float>(c.data() + 4, offset);
  return c;
}

TEST_CASE("Calibracao de campo: o padrao e A = 1 e B = 0",
          "[depthfield]") {
  auto c = DefaultDepthFieldCalibration();
  REQUIRE(DepthFieldScale(c) == 1.0f);
  REQUIRE(DepthFieldOffset(c) == 0.0f);
  for (size_t i = 8; i < c.size(); ++i) {
    REQUIRE(c[i] == 0);
  }
}

TEST_CASE("Calibracao de campo: o Store so guarda A e B", "[depthfield]") {
  auto c = StoredDepthFieldCalibration(Make(0.879746f, 45.1647f, 0xAB));
  REQUIRE(DepthFieldScale(c) == 0.879746f);
  REQUIRE(DepthFieldOffset(c) == 45.1647f);
  for (size_t i = 8; i < c.size(); ++i) {
    REQUIRE(c[i] == 0);
  }
}

TEST_CASE("Calibracao de campo: escala fora de 0,5 a 1,5 vira 1 e 0",
          "[depthfield]") {
  auto kept = AppliedDepthFieldCalibration(Make(1.5f, 7.0f, 0x11));
  REQUIRE(DepthFieldScale(kept) == 1.5f);
  REQUIRE(DepthFieldOffset(kept) == 7.0f);
  REQUIRE(kept[20] == 0x11);
  for (float bad : {0.0f, 0.49f, 1.51f, -1.0f}) {
    auto c = AppliedDepthFieldCalibration(Make(bad, 9.0f, 0x22));
    REQUIRE(DepthFieldScale(c) == 1.0f);
    REQUIRE(DepthFieldOffset(c) == 0.0f);
    // The rest of the 48 bytes stays as sent.
    REQUIRE(c[20] == 0x22);
  }
}

}  // namespace
