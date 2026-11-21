/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <cstdint>
#include <cstring>
#include <vector>

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/context_capture.h"

namespace {

using namespace xe::kernel::util;

uint32_t Be32(const std::vector<uint8_t>& v, size_t at) {
  return (uint32_t(v[at]) << 24) | (uint32_t(v[at + 1]) << 16) |
         (uint32_t(v[at + 2]) << 8) | uint32_t(v[at + 3]);
}
uint64_t Be64(const std::vector<uint8_t>& v, size_t at) {
  return (uint64_t(Be32(v, at)) << 32) | Be32(v, at + 4);
}

CapturedContext Sample() {
  CapturedContext c = {};
  c.flags = 0x5;
  c.msr = 0x1234;
  c.iar = 0x82001230;
  c.lr = 0x82001234;
  c.ctr = 0x1122334455667788ull;
  for (int i = 0; i < 32; ++i) {
    c.r[i] = 0x0100000000000000ull * (i + 1) + 0x00000000A0000000ull + i;
  }
  c.cr = 0x28000042;
  c.xer = 0xE0000000;
  return c;
}

TEST_CASE("WriteCapturedContext puts each field at its offset", "[context]") {
  std::vector<uint8_t> out(0x230, 0xCC);
  const CapturedContext c = Sample();
  WriteCapturedContext(out.data(), c);

  REQUIRE(Be32(out, 0x0) == 0x5);
  REQUIRE(Be32(out, 0x4) == 0x1234);
  REQUIRE(Be32(out, 0x8) == 0x82001230);
  REQUIRE(Be32(out, 0xC) == 0x82001234);
  REQUIRE(Be64(out, 0x10) == 0x1122334455667788ull);
  for (int i = 0; i < 32; ++i) {
    REQUIRE(Be64(out, 0x18 + i * 8) == c.r[i]);
  }
  REQUIRE(Be32(out, 0x118) == 0x28000042);
  REQUIRE(Be32(out, 0x11C) == 0xE0000000);
}

TEST_CASE("WriteCapturedContext is big endian", "[context]") {
  std::vector<uint8_t> out(0x230, 0);
  CapturedContext c = {};
  c.iar = 0x01020304;
  WriteCapturedContext(out.data(), c);
  REQUIRE(out[0x8] == 0x01);
  REQUIRE(out[0xB] == 0x04);
}

TEST_CASE("WriteCapturedContext leaves what comes after the xer alone",
          "[context]") {
  std::vector<uint8_t> out(0x230, 0xCC);
  WriteCapturedContext(out.data(), Sample());
  // The fields that are not known: the FPSCR, the floating point registers.
  for (size_t i = context_layout::kFilledSize; i < out.size(); ++i) {
    REQUIRE(out[i] == 0xCC);
  }
  // The ctr is 64 bits, to the registers at 0x18.
  REQUIRE(Be32(out, 0x14) == 0x55667788);
}

TEST_CASE("The registers end where the cr starts", "[context]") {
  REQUIRE(context_layout::kGpr + 32 * 8 == context_layout::kCr);
  REQUIRE(context_layout::kCr + 4 == context_layout::kXer);
  REQUIRE(context_layout::kXer + 4 == context_layout::kFilledSize);
}

}  // namespace
