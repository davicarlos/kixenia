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
  // Unpack and MapThroughTable in one pass, 8 samples (11 bytes) at a time:
  // the same words in a quarter of the time (4D53090F asks 30 times a second
  // from a CPU its audio mixer shares). From the end, so |dst| may be |src|.
  std::vector<uint8_t> copy;
  if (src != dst && src < dst + kUnpackedBytes && dst < src + kPackedBytes) {
    // Overlapping but not the same buffer: through a copy.
    copy.assign(src, src + kPackedBytes);
    src = copy.data();
  }
  const bool mapped = UsesKernelTable(table_mode);
  for (uint32_t group = kDepthSamples / 8; group-- > 0;) {
    const uint8_t* in = src + group * 11;
    uint64_t hi = 0;
    for (int b = 0; b < 8; ++b) {
      hi = hi << 8 | in[b];
    }
    const uint32_t lo = uint32_t(in[8]) << 16 | uint32_t(in[9]) << 8 | in[10];
    uint16_t samples[8];
    // 88 bits: the first 64 in |hi|, the last 24 in |lo|.
    samples[0] = uint16_t(hi >> 53);
    samples[1] = uint16_t(hi >> 42);
    samples[2] = uint16_t(hi >> 31);
    samples[3] = uint16_t(hi >> 20);
    samples[4] = uint16_t(hi >> 9);
    samples[5] = uint16_t((hi << 2) | (lo >> 22));
    samples[6] = uint16_t(lo >> 11);
    samples[7] = uint16_t(lo);
    uint8_t* out = dst + group * 16;
    for (int s = 0; s < 8; ++s) {
      uint16_t w = samples[s] & 0x7FF;
      if (mapped) {
        w = table[w];
      }
      out[2 * s] = uint8_t(w >> 8);
      out[2 * s + 1] = uint8_t(w);
    }
  }
  *length = kUnpackedBytes;
  return kStatusSuccess;
}

}  // namespace kinect_depth_output
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_DEPTH_OUTPUT_H_
