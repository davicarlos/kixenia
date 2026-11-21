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
  c.flags = context_layout::kCaptureFlags;
  c.msr = 0x1234;
  c.iar = 0x82001230;
  c.lr = 0x82001234;
  c.ctr = 0x1122334455667788ull;
  for (int i = 0; i < 32; ++i) {
    c.r[i] = 0x0100000000000000ull * (i + 1) + 0x00000000A0000000ull + i;
    c.fpr[i] = 0x3FF0000000000000ull + uint64_t(i);
  }
  c.cr = 0x28000042;
  c.xer = 0xE0000000;
  c.fpscr = 0x00000000FFF80000ull;
  c.mode_word = 0xCAFEF00D;
  for (int k = 0; k < 16; ++k) c.vscr[k] = uint8_t(0xB0 + k);
  for (int i = 0; i < 128; ++i) {
    for (int k = 0; k < 16; ++k) c.vr[i][k] = uint8_t(i * 16 + k);
  }
  return c;
}

TEST_CASE("WriteCapturedContext puts each field at its offset", "[context]") {
  std::vector<uint8_t> out(context_layout::kSize, 0xCC);
  const CapturedContext c = Sample();
  WriteCapturedContext(out.data(), c);

  REQUIRE(Be32(out, 0x0) == 0x17);
  REQUIRE(Be32(out, 0x4) == 0x1234);
  REQUIRE(Be32(out, 0x8) == 0x82001230);
  REQUIRE(Be32(out, 0xC) == 0x82001234);
  REQUIRE(Be64(out, 0x10) == 0x1122334455667788ull);
  for (int i = 0; i < 32; ++i) {
    REQUIRE(Be64(out, 0x18 + i * 8) == c.r[i]);
  }
  REQUIRE(Be32(out, 0x118) == 0x28000042);
  REQUIRE(Be32(out, 0x11C) == 0xE0000000);
  // The floating point part: the FPSCR and the 32 registers.
  REQUIRE(Be64(out, 0x120) == 0x00000000FFF80000ull);
  REQUIRE(Be32(out, 0x124) == 0xFFF80000);  // the register is the low word
  for (int i = 0; i < 32; ++i) {
    REQUIRE(Be64(out, 0x128 + i * 8) == c.fpr[i]);
  }
  REQUIRE(Be32(out, 0x228) == 0xCAFEF00D);
  REQUIRE(Be32(out, 0x22C) == 0);
}

TEST_CASE("The vector part is VSCR then 128 registers of 16 bytes", "[context]") {
  std::vector<uint8_t> out(context_layout::kSize, 0xCC);
  WriteCapturedContext(out.data(), Sample());
  for (int k = 0; k < 16; ++k) REQUIRE(out[0x230 + k] == 0xB0 + k);
  // VR0, VR1 and the last, VMX128 included.
  REQUIRE(out[0x240] == 0x00);
  REQUIRE(out[0x240 + 15] == 0x0F);
  REQUIRE(out[0x250] == 0x10);
  REQUIRE(out[0x240 + 127 * 16] == uint8_t(127 * 16));
  REQUIRE(out[0x240 + 127 * 16 + 15] == uint8_t(127 * 16 + 15));
}

TEST_CASE("WriteCapturedContext is big endian", "[context]") {
  std::vector<uint8_t> out(context_layout::kSize, 0);
  CapturedContext c = {};
  c.iar = 0x01020304;
  WriteCapturedContext(out.data(), c);
  REQUIRE(out[0x8] == 0x01);
  REQUIRE(out[0xB] == 0x04);
}

TEST_CASE("The structure ends where the registers do", "[context]") {
  REQUIRE(context_layout::kGpr + 32 * 8 == context_layout::kCr);
  REQUIRE(context_layout::kCr + 4 == context_layout::kXer);
  REQUIRE(context_layout::kXer + 4 == context_layout::kFpscr);
  REQUIRE(context_layout::kFpscr + 8 == context_layout::kFpr);
  REQUIRE(context_layout::kFpr + 32 * 8 == context_layout::kModeWord);
  REQUIRE(context_layout::kVscr + 16 == context_layout::kVr);
  // 2624 bytes, as the kernel copies it.
  REQUIRE(context_layout::kVr + 128 * 16 == context_layout::kSize);
  REQUIRE(context_layout::kSize == 2624);
  REQUIRE(context_layout::kCaptureFlags == 0x17);
}

}  // namespace
