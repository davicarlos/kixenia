/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/depth_table.h"

namespace {

using namespace xe::kernel::util;

// A typical Kinect: 7.5 cm emitter baseline, 120 cm reference plane.
DepthTableParams Typical() {
  DepthTableParams p;
  p.dcmos_emitter_distance = 7.5f;
  p.reference_distance = 120.0f;
  p.reference_pixel_size = 0.1042f;
  p.const_shift = 200;
  return p;
}

double Unclipped(const DepthTableParams& p, int raw, double offset) {
  const double metric =
      (double(raw - 4 * p.const_shift) * 0.25 - offset) *
      double(p.reference_pixel_size);
  return 10.0 *
         (metric * double(p.reference_distance) /
              (double(p.dcmos_emitter_distance) - metric) +
          double(p.reference_distance));
}

TEST_CASE("Tabela de profundidade: sem o -0,375 do libfreenect",
          "[depthtable]") {
  auto p = Typical();
  auto t = BuildDepthTable(p);
  REQUIRE(t.size() == 0x2000);
  // At raw 800 (4 * const_shift) the depth is the reference plane.
  REQUIRE(t[800] == 1200);
  for (int raw : {700, 750, 900, 1000}) {
    const double mm = Unclipped(p, raw, 0.0);
    REQUIRE(mm > 800.0);
    REQUIRE(mm < 4000.0);
    REQUIRE(t[raw] == uint16_t(int64_t(mm)));
    // The libfreenect table would differ.
    REQUIRE(uint16_t(int64_t(Unclipped(p, raw, 0.375))) != t[raw]);
  }
}

TEST_CASE("Tabela de profundidade: so de 800 a 4000 mm, entradas 1 a 2047",
          "[depthtable]") {
  auto t = BuildDepthTable(Typical());
  REQUIRE(t[0] == 0);
  for (uint32_t raw = 2048; raw < 0x2000; ++raw) {
    REQUIRE(t[raw] == 0);
  }
  bool any = false;
  for (uint32_t raw = 1; raw < 2048; ++raw) {
    if (t[raw]) {
      any = true;
      REQUIRE(t[raw] > 800);
      REQUIRE(t[raw] < 4000);
    }
  }
  REQUIRE(any);
  // Far raws go past 4000 mm or behind the emitter, near ones under 800.
  REQUIRE(t[1] == 0);
  REQUIRE(t[1100] == 0);
}

TEST_CASE("Tabela de profundidade: correcoes do sensor e do painel",
          "[depthtable]") {
  auto p = Typical();
  p.sensor_scale = 1.25f;
  p.sensor_offset = 20.0f;
  p.field_scale = 0.8f;
  p.field_offset = -10.0f;
  auto t = BuildDepthTable(p);
  const double z = Unclipped(p, 800, 0.0);
  const double mm = ((z - 20.0) / 1.25 + 10.0) / double(0.8f);
  REQUIRE(t[800] == uint16_t(int64_t(mm)));
}

TEST_CASE("Tabela de profundidade: escala fora de 0,5 a 1,5 vira 1 e 0",
          "[depthtable]") {
  auto plain = BuildDepthTable(Typical());
  auto p = Typical();
  p.sensor_scale = 0.0f;
  p.sensor_offset = 300.0f;
  p.field_scale = 2.0f;
  p.field_offset = 50.0f;
  REQUIRE(BuildDepthTable(p) == plain);
  float s = 1.5f, o = 3.0f;
  DepthTableSaneScale(s, o);
  REQUIRE(s == 1.5f);
  REQUIRE(o == 3.0f);
}

}  // namespace
