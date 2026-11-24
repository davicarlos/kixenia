/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <vector>

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/pdata_lookup.h"

namespace {

using namespace xe::kernel::util;

// word1 com comprimento em palavras nos bits 8..29.
uint32_t W1(uint32_t words, uint32_t flags = 0) {
  return (words << 8) | flags;
}

TEST_CASE("pdata: comprimento em bytes", "[seh]") {
  REQUIRE(PdataLengthBytes(W1(10)) == 40);
  REQUIRE(PdataLengthBytes(W1(10, 0xC00000FF)) == 40);  // flags não contam
  REQUIRE(PdataEnd({0x82000000, W1(4)}) == 0x82000010);
}

TEST_CASE("pdata: busca binária", "[seh]") {
  std::vector<PdataEntry> t = {{0x1000, W1(4)},  // 0x1000-0x1010
                               {0x1010, W1(8)},  // 0x1010-0x1030
                               {0x2000, W1(2)},  // 0x2000-0x2008
                               {0x3000, W1(16)}};
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x1000) == 0);
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x100C) == 0);
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x1010) == 1);  // end exclusivo
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x2004) == 2);
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x303C) == 3);
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x2008) == -1);  // buraco
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x0FFC) == -1);
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x3040) == -1);
  REQUIRE(FindPdataEntry(t.data(), 0, 0x1000) == -1);
}

// Entradas com outro tipo de campo (como as lidas do convidado, em be<>).
struct WrappedU32 {
  uint32_t v;
  operator uint32_t() const { return v; }
};
struct OtherEntry {
  WrappedU32 begin;
  WrappedU32 word1;
};

TEST_CASE("pdata: busca em outro tipo de entrada", "[seh]") {
  std::vector<OtherEntry> t = {{{0x1000}, {W1(4)}}, {{0x2000}, {W1(2)}}};
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x2004) == 1);
  REQUIRE(FindPdataEntry(t.data(), t.size(), 0x1800) == -1);
}

}  // namespace
