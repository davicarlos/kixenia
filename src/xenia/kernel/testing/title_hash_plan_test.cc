/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/title_hash_plan.h"

namespace {

using namespace xe::kernel::util;

TitleHashModule FourPages() {
  TitleHashModule m;
  m.load_address = 0x82000000;
  m.image_size = 0x4000;
  m.image_flags = 0;
  // Code (flag 1) for 2 pages, data (flag 2) for 1, read-only (3) for 1.
  m.page_descriptors = {(2u << 4) | 1, (1u << 4) | 2, (1u << 4) | 3};
  m.text = {0x82000000, 0x82002000};
  m.rdata = {0x82003000, 0x82004000};
  return m;
}

TEST_CASE("XexTitleHash: so paginas de codigo e somente leitura",
          "[titlehash]") {
  auto m = FourPages();
  auto r = TitleHashModuleRanges(m);
  REQUIRE(r.size() == 3);
  REQUIRE(r[0].start == 0x82000000);
  REQUIRE(r[1].start == 0x82001000);
  REQUIRE(r[2].start == 0x82003000);
  REQUIRE(r[2].end == 0x82004000);
}

TEST_CASE("XexTitleHash: registros de import e exports ficam fora",
          "[titlehash]") {
  auto m = FourPages();
  m.import_records = {0x82003010, 0x82003014, 0x82001100, 0x82001110};
  m.export_table = 0x82000800;
  TitleHashRange x[3];
  TitleHashExclusions(m, x);
  REQUIRE(x[0].start == 0x82003010);
  REQUIRE(x[0].end == 0x82003018);
  REQUIRE(x[1].start == 0x82001100);
  REQUIRE(x[1].end == 0x82001120);
  REQUIRE(x[2].start == 0x82000800);
  REQUIRE(x[2].end == 0x82000810);

  auto r = TitleHashModuleRanges(m);
  // Pagina 0 sem o cabecalho de exports, pagina 1 sem os thunks, pagina 3
  // sem os registros de .rdata.
  REQUIRE(r.size() == 6);
  REQUIRE(r[0].start == 0x82000000);
  REQUIRE(r[0].end == 0x82000800);
  REQUIRE(r[1].start == 0x82000810);
  REQUIRE(r[1].end == 0x82001000);
  REQUIRE(r[2].end == 0x82001100);
  REQUIRE(r[3].start == 0x82001120);
  REQUIRE(r[4].end == 0x82003010);
  REQUIRE(r[5].start == 0x82003018);
}

TEST_CASE("XexTitleHash: paginas de 64 KiB com a flag", "[titlehash]") {
  REQUIRE(TitleHashPageSize(0) == 0x1000);
  REQUIRE(TitleHashPageSize(0x10000000) == 0x10000);
}

}  // namespace
