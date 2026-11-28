/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_DEPTH_OUTPUT_H_
#define XENIA_KERNEL_UTIL_KINECT_DEPTH_OUTPUT_H_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace xe {
namespace kernel {
namespace util {
namespace kinect_depth_output {

// The depth a title reads (kernel 17559). A frame is 640x480 11-bit samples,
// packed big-endian from the high bit: 0x67200 bytes. Unpacked it is
// 640x480 big-endian u16, 0x96000 bytes.
constexpr uint32_t kDepthSamples = 640 * 480;
constexpr uint32_t kPackedBytes = 0x67200;
constexpr uint32_t kUnpackedBytes = 0x96000;
// The kernel's own table, from 0x8014DDD8: entry 0 and those out of range
// stay 0.
constexpr uint32_t kKernelTableEntries = 2048;

// NTSTATUS values of code 30 (0x80151748).
constexpr uint32_t kStatusSuccess = 0;
constexpr uint32_t kStatusInvalidParameter = 0xC000000D;
constexpr uint32_t kStatusUnsuccessful = 0xC0000001;

// The delivery (0x8014F180): the kernel unpacks only while code 33's flag
// (its request +0x1C, kept in ctx+7664) is 0. Titles that set it read the
// packed frame and unpack it themselves.
inline bool KernelUnpacks(uint32_t packed_flag) { return packed_flag == 0; }

// Code 24's +4 (ctx+800): 1 hands out the raw samples, anything else maps
// them through the kernel's table (0x801517DC).
inline bool UsesKernelTable(uint32_t table_mode) { return table_mode != 1; }

// 0x801512A0: every sample masked to 11 bits into a big-endian word, 2047
// ("no depth") kept as it is. |out| may be |packed| itself: it is unpacked
// from the end.
inline void Unpack(const uint8_t* packed, uint8_t* out) {
  for (uint32_t i = kDepthSamples; i-- > 0;) {
    const uint32_t bit = i * 11;
    const uint32_t byte = bit >> 3;
    // Three bytes hold any 11 bits; the last sample ends on the last byte.
    uint32_t window = uint32_t(packed[byte]) << 16;
    if (byte + 1 < kPackedBytes) {
      window |= uint32_t(packed[byte + 1]) << 8;
    }
    if (byte + 2 < kPackedBytes) {
      window |= packed[byte + 2];
    }
    const uint16_t sample =
        uint16_t((window >> (24 - 11 - (bit & 7))) & 0x7FF);
    out[2 * i] = uint8_t(sample >> 8);
    out[2 * i + 1] = uint8_t(sample);
  }
}

// With a table mode other than 1 each word w becomes table[w < 2048 ? w : 0]
// (0x801517DC-0x80151820).
inline void MapThroughTable(uint8_t* words, const uint16_t* table) {
  for (uint32_t i = 0; i < kDepthSamples; ++i) {
    const uint16_t w = uint16_t(words[2 * i] << 8 | words[2 * i + 1]);
    const uint16_t v = table[w < kKernelTableEntries ? w : 0];
    words[2 * i] = uint8_t(v >> 8);
    words[2 * i + 1] = uint8_t(v);
  }
}

// 0x80151748 (code 30, and the delivery while the flag is 0): unpacks
// |src_length| bytes of |src| into |dst|, which has |*length| bytes of room.
// Sets *length to the bytes written (0 on a failure) and returns the status.
inline uint32_t UnpackCall(const uint8_t* src, uint32_t src_length,
                           uint8_t* dst, uint32_t* length,
                           uint32_t table_mode, const uint16_t* table) {
  if (*length < kUnpackedBytes) {
    *length = 0;
    return kStatusInvalidParameter;
  }
  if (src_length != kPackedBytes) {
    *length = 0;
    return kStatusUnsuccessful;
  }
  if (src == dst) {
    Unpack(src, dst);
  } else {
    // Through a copy: the title's buffers may overlap.
    std::vector<uint8_t> copy(src, src + kPackedBytes);
    Unpack(copy.data(), dst);
  }
  if (UsesKernelTable(table_mode)) {
    MapThroughTable(dst, table);
  }
  *length = kUnpackedBytes;
  return kStatusSuccess;
}

}  // namespace kinect_depth_output
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_DEPTH_OUTPUT_H_
