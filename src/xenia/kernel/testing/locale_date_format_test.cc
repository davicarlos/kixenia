/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/locale_date_format.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XamGetLocaleDateFormat: pais da tabela", "[datefmt]") {
  REQUIRE(LocaleDateFormat(13, 0x00FF) == 0);  // Brasil
  REQUIRE(LocaleDateFormat(1, 0x00FF) == 2);
  REQUIRE(LocaleDateFormat(6, 0x00FF) == 1);
  REQUIRE(LocaleDateFormat(20, 0x00FF) == 4);
  REQUIRE(LocaleDateFormat(103, 0x00FF) == 3);
  REQUIRE(LocaleDateFormat(111, 0x00FF) == 2);
}

TEST_CASE("XamGetLocaleDateFormat: padrao pela regiao", "[datefmt]") {
  REQUIRE(LocaleDateFormat(2, 0x00FF) == 3);
  REQUIRE(LocaleDateFormat(2, 0x0101) == 5);
  REQUIRE(LocaleDateFormat(2, 0x0102) == 4);
  REQUIRE(LocaleDateFormat(2, 0x0201) == 2);
  REQUIRE(LocaleDateFormat(0, 0x0101) == 5);
  REQUIRE(LocaleDateFormat(112, 0x0102) == 4);
}

}  // namespace
