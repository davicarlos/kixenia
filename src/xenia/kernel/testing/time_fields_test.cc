/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/time_fields.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("RtlTimeToTimeFields: FILETIME 0 é 1601-01-01, segunda",
          "[timefields]") {
  auto f = TimeToFields(0);
  REQUIRE(f.year == 1601);
  REQUIRE(f.month == 1);
  REQUIRE(f.day == 1);
  REQUIRE(f.hour == 0);
  REQUIRE(f.weekday == 1);
}

TEST_CASE("RtlTimeToTimeFields: duração curta e data conhecida",
          "[timefields]") {
  // 1 h 23 min 45,678 s
  auto f = TimeToFields((((1 * 60 + 23) * 60 + 45) * 1000 + 678) * 10000ull);
  REQUIRE(f.year == 1601);
  REQUIRE(f.hour == 1);
  REQUIRE(f.minute == 23);
  REQUIRE(f.second == 45);
  REQUIRE(f.milliseconds == 678);
  // 2000-03-01 00:00 UTC (quarta-feira) = 125963424000000000.
  auto g = TimeToFields(125963424000000000ull);
  REQUIRE(g.year == 2000);
  REQUIRE(g.month == 3);
  REQUIRE(g.day == 1);
  REQUIRE(g.weekday == 3);
}

TEST_CASE("RtlTimeFieldsToTime: ida e volta e campos inválidos",
          "[timefields]") {
  TimeFields f = {2024, 2, 29, 13, 5, 7, 250, 0};
  uint64_t t = 0;
  REQUIRE(FieldsToTime(f, t));
  auto g = TimeToFields(t);
  REQUIRE(g.year == 2024);
  REQUIRE(g.month == 2);
  REQUIRE(g.day == 29);
  REQUIRE(g.hour == 13);
  REQUIRE(g.milliseconds == 250);
  TimeFields base = {1601, 1, 1, 0, 0, 0, 0, 0};
  REQUIRE(FieldsToTime(base, t));
  REQUIRE(t == 0);
  TimeFields bad = {2023, 2, 29, 0, 0, 0, 0, 0};
  REQUIRE_FALSE(FieldsToTime(bad, t));
  TimeFields early = {1600, 12, 31, 0, 0, 0, 0, 0};
  REQUIRE_FALSE(FieldsToTime(early, t));
}

}  // namespace
