/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_VERSION_H_
#define XENIA_KERNEL_UTIL_KINECT_VERSION_H_

#include <array>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {
namespace kinect_version {

// GM 0x00's reply data, little-endian, as the kernel 17559 keeps it
// (0x80151BF0): bytes 0/1, u16 +2, u32 +4, u16 +8, bytes 12/13, u16 +14 and
// u16 +16. +10 and +11 are never read.
using FirmwareVersion = std::array<uint8_t, 18>;

// A Kinect 1473's (firmware 5.1 build 4, read from one), for a camera whose
// version wasn't read. Its u16 +8 (0x205) is at least 0x201, the threshold of
// the fan register and of code 46's tables.
inline FirmwareVersion DefaultFirmwareVersion() {
  return {0x01, 0x05, 0x04, 0x00, 0x20, 0x20, 0x21, 0x00, 0x05,
          0x02, 0x00, 0x00, 0x02, 0x01, 0x10, 0x08, 0x00, 0x00};
}

inline uint16_t VersionU16(const FirmwareVersion& v, size_t at) {
  return uint16_t(v[at] | v[at + 1] << 8);
}

// (b >> 4) * 10 + (b & 15), as 0x8014CCBC computes it.
inline uint8_t Bcd(uint8_t b) { return uint8_t((b >> 4) * 10 + (b & 15)); }

// PsCam code 13 (0x8014CC78): 18 bytes from the request's +4, big-endian.
// +4 byte 1, +5 byte 0, +6 u16 +2, +8 u32 +4, +12 u16 +8, +14 ctx+602 (never
// written, so 0), +16/+17 BCD of bytes 12/13, +18/+20 BCD(high) * 100 +
// BCD(low) of u16 +14 and +16.
inline std::array<uint8_t, 18> PsCamVersionReply(const FirmwareVersion& v) {
  std::array<uint8_t, 18> out = {};
  auto put16 = [&out](size_t at, uint16_t x) {
    out[at] = uint8_t(x >> 8);
    out[at + 1] = uint8_t(x);
  };
  auto bcd16 = [](uint16_t x) {
    return uint16_t(Bcd(uint8_t(x >> 8)) * 100 + Bcd(uint8_t(x)));
  };
  out[0] = v[1];
  out[1] = v[0];
  put16(2, VersionU16(v, 2));
  const uint32_t word = uint32_t(v[4]) | uint32_t(v[5]) << 8 |
                        uint32_t(v[6]) << 16 | uint32_t(v[7]) << 24;
  out[4] = uint8_t(word >> 24);
  out[5] = uint8_t(word >> 16);
  out[6] = uint8_t(word >> 8);
  out[7] = uint8_t(word);
  put16(8, VersionU16(v, 8));
  put16(10, 0);
  out[12] = Bcd(v[12]);
  out[13] = Bcd(v[13]);
  put16(14, bcd16(VersionU16(v, 14)));
  put16(16, bcd16(VersionU16(v, 16)));
  return out;
}

}  // namespace kinect_version
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_VERSION_H_
