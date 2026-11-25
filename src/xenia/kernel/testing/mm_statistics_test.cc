/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/mm_statistics.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("MmQueryStatistics: tamanho menor que 104 é recusado", "[mm]") {
  REQUIRE_FALSE(MmStatisticsLayoutForSize(0).accepted);
  REQUIRE_FALSE(MmStatisticsLayoutForSize(103).accepted);
}

TEST_CASE("MmQueryStatistics: 104..111 aceito sem campos extras", "[mm]") {
  for (uint32_t size : {104u, 108u, 111u}) {
    MmStatisticsLayout l = MmStatisticsLayoutForSize(size);
    REQUIRE(l.accepted);
    REQUIRE_FALSE(l.write_extended);
  }
}

TEST_CASE("MmQueryStatistics: 112 ou mais grava +104 e +108", "[mm]") {
  for (uint32_t size : {112u, 200u}) {
    MmStatisticsLayout l = MmStatisticsLayoutForSize(size);
    REQUIRE(l.accepted);
    REQUIRE(l.write_extended);
  }
}

}  // namespace
