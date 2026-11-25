/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/display_info.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("VdInitializeScalerCommandBuffer: campos do cache de display",
          "[display_info]") {
  ScalerOverscanWords ov{0x00010030, 0x0002001B, 0x0003002C, 0x00040019};
  ScalerDisplayFields f = ScalerFieldsFromCommandBuffer(
      (16u << 16) | 8u, (1248u << 16) | 704u, (1280u << 16) | 720u,
      (1270u << 16) | 719u, 7, 5, ov);
  REQUIRE(f.front_buffer_width == 1280);  // 1270 alinhado a 32
  REQUIRE(f.front_buffer_height == 720);  // 719 arredondado para par
  REQUIRE(f.source_x1 == 16);
  REQUIRE(f.source_y1 == 8);
  REQUIRE(f.source_x2 == 16 + 1248);
  REQUIRE(f.source_y2 == 8 + 704);
  REQUIRE(f.scaled_output_width == 1280);
  REQUIRE(f.scaled_output_height == 720);
  REQUIRE(f.vertical_filter_type == 7);
  REQUIRE(f.horizontal_filter_type == 5);
  // Overscan vem do bloco do jogo (16 bits baixos), não de 320/180 fixos.
  REQUIRE(f.overscan_left == 0x30);
  REQUIRE(f.overscan_top == 0x1B);
  REQUIRE(f.overscan_right == 0x2C);
  REQUIRE(f.overscan_bottom == 0x19);
}

TEST_CASE("VdInitializeScalerCommandBuffer: bloco zerado dá overscan 0",
          "[display_info]") {
  ScalerDisplayFields f = ScalerFieldsFromCommandBuffer(
      0, (1280u << 16) | 720u, (1280u << 16) | 720u, (1280u << 16) | 720u, 0,
      0, ScalerOverscanWords{});
  REQUIRE(f.overscan_left == 0);
  REQUIRE(f.overscan_top == 0);
  REQUIRE(f.overscan_right == 0);
  REQUIRE(f.overscan_bottom == 0);
}

}  // namespace
