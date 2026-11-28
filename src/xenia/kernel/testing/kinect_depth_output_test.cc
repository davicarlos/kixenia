/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <vector>

#include "xenia/kernel/util/kinect_depth_output.h"

namespace {

using namespace xe::kernel::util::kinect_depth_output;

std::vector<uint16_t> Samples() {
  std::vector<uint16_t> s(kDepthSamples);
  for (uint32_t i = 0; i < kDepthSamples; ++i) {
    s[i] = uint16_t((i * 37 + 5) & 0x7FF);
  }
  s[0] = 2047;
  s[1] = 0;
  s[kDepthSamples - 1] = 2047;
  return s;
}

// Packs 11-bit samples big-endian from the high bit.
std::vector<uint8_t> Pack(const std::vector<uint16_t>& s) {
  std::vector<uint8_t> out(kPackedBytes, 0);
  for (uint32_t i = 0; i < kDepthSamples; ++i) {
    for (uint32_t b = 0; b < 11; ++b) {
      if (s[i] & (1u << (10 - b))) {
        const uint32_t bit = i * 11 + b;
        out[bit >> 3] |= uint8_t(0x80 >> (bit & 7));
      }
    }
  }
  return out;
}

uint16_t Word(const std::vector<uint8_t>& w, uint32_t i) {
  return uint16_t(w[2 * i] << 8 | w[2 * i + 1]);
}

TEST_CASE("Kinect depth output: who unpacks", "[kinectdepthout]") {
  // Titles send code 33 with 1 and unpack the frame themselves.
  REQUIRE_FALSE(KernelUnpacks(1));
  REQUIRE(KernelUnpacks(0));
  REQUIRE_FALSE(UsesKernelTable(1));
  REQUIRE(UsesKernelTable(0));
  REQUIRE(UsesKernelTable(2));
}

TEST_CASE("Kinect depth output: 0x801512A0 keeps 2047", "[kinectdepthout]") {
  const auto samples = Samples();
  const auto packed = Pack(samples);
  std::vector<uint8_t> out(kUnpackedBytes, 0xCC);
  Unpack(packed.data(), out.data());
  for (uint32_t i = 0; i < kDepthSamples; ++i) {
    REQUIRE(Word(out, i) == samples[i]);
  }
  REQUIRE(Word(out, 0) == 2047);
}

TEST_CASE("Kinect depth output: unpacked in place", "[kinectdepthout]") {
  const auto samples = Samples();
  std::vector<uint8_t> buffer(kUnpackedBytes, 0);
  const auto packed = Pack(samples);
  std::copy(packed.begin(), packed.end(), buffer.begin());
  uint32_t length = kUnpackedBytes;
  std::vector<uint16_t> table(kKernelTableEntries, 0);
  REQUIRE(UnpackCall(buffer.data(), kPackedBytes, buffer.data(), &length, 1,
                     table.data()) == kStatusSuccess);
  REQUIRE(length == kUnpackedBytes);
  for (uint32_t i = 0; i < kDepthSamples; ++i) {
    REQUIRE(Word(buffer, i) == samples[i]);
  }
}

TEST_CASE("Kinect depth output: the kernel table for modes other than 1",
          "[kinectdepthout]") {
  const auto samples = Samples();
  const auto packed = Pack(samples);
  std::vector<uint16_t> table(kKernelTableEntries);
  for (uint32_t i = 0; i < kKernelTableEntries; ++i) {
    table[i] = uint16_t(i ? 4000 - i : 0);
  }
  std::vector<uint8_t> out(kUnpackedBytes);
  uint32_t length = kUnpackedBytes;
  REQUIRE(UnpackCall(packed.data(), kPackedBytes, out.data(), &length, 0,
                     table.data()) == kStatusSuccess);
  for (uint32_t i = 0; i < kDepthSamples; ++i) {
    REQUIRE(Word(out, i) == table[samples[i]]);
  }
}

TEST_CASE("Kinect depth output: code 30's checks", "[kinectdepthout]") {
  std::vector<uint8_t> packed(kPackedBytes, 0);
  std::vector<uint8_t> out(kUnpackedBytes);
  std::vector<uint16_t> table(kKernelTableEntries, 0);
  uint32_t length = kUnpackedBytes - 1;
  REQUIRE(UnpackCall(packed.data(), kPackedBytes, out.data(), &length, 1,
                     table.data()) == kStatusInvalidParameter);
  REQUIRE(length == 0);
  length = kUnpackedBytes;
  REQUIRE(UnpackCall(packed.data(), kPackedBytes - 2, out.data(), &length, 1,
                     table.data()) == kStatusUnsuccessful);
  REQUIRE(length == 0);
}

}  // namespace
