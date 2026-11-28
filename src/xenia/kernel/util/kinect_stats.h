/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_STATS_H_
#define XENIA_KERNEL_UTIL_KINECT_STATS_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace xe {
namespace kernel {
namespace util {
namespace kinect_stats {

// The camera's counters as kernel 17559 keeps them in its context, from
// ctx+4900 to ctx+5001, which PsCam codes 8 (0x8014CF04) and 37 (0x8014CFA8)
// hand out.
struct StreamStats {
  uint32_t delivered = 0;  // completed with status 0 (0x8014F12C)
  uint32_t failed = 0;     // completed with an error (0x8014F1C4)
  uint32_t no_buffer = 0;  // started with no request queued
  uint32_t starts = 0;     // starts that got a buffer (0x8014F8C0)
  uint32_t middles = 0;
  uint32_t ends = 0;
};

struct Stats {
  StreamStats depth;        // ctx+4904...
  StreamStats color;        // ctx+4944...
  uint32_t out_of_sync = 0;  // unknown packet types, both streams (+4984)
  uint32_t overflows = 0;    // bytes past a frame (+4988)
  uint32_t restarts = 0;     // starts with a frame pending (+4996)
  // +4992 is never written; +5000 (u16) counts failed physical allocations
  // (0x8014DB00); +4928..+4936 and +4968..+4976 come from the color
  // camera's control readback. Kixenia has none of them: 0.
};

// ctx+4900 to ctx+5003 as the kernel lays them out, big-endian. The words at
// +4900, +4940 and +4980 are never written: 0.
constexpr size_t kImageBytes = 104;
using Image = std::array<uint8_t, kImageBytes>;

namespace detail {
inline void Put32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24);
  p[1] = uint8_t(v >> 16);
  p[2] = uint8_t(v >> 8);
  p[3] = uint8_t(v);
}
inline void PutStream(uint8_t* block, const StreamStats& s) {
  Put32(block + 4, s.delivered);
  Put32(block + 8, s.failed);
  Put32(block + 12, s.no_buffer);
  Put32(block + 16, s.starts);
  Put32(block + 20, s.middles);
  Put32(block + 24, s.ends);
}
}  // namespace detail

inline Image ContextImage(const Stats& stats) {
  Image image = {};
  detail::PutStream(image.data(), stats.depth);        // ctx+4900
  detail::PutStream(image.data() + 40, stats.color);   // ctx+4940
  detail::Put32(image.data() + 84, stats.out_of_sync);  // ctx+4984
  detail::Put32(image.data() + 88, stats.overflows);    // ctx+4988
  detail::Put32(image.data() + 96, stats.restarts);     // ctx+4996
  return image;
}

// Code 8's request: 156 bytes from +4 zeroed, then the counters at fixed
// offsets (0x8014CF0C-0x8014CFA0).
constexpr size_t kCode8RequestBytes = 160;
inline void WriteCode8(const Stats& stats, uint8_t* request) {
  using detail::Put32;
  std::memset(request + 4, 0, kCode8RequestBytes - 4);
  Put32(request + 32, stats.color.delivered);   // 4944
  Put32(request + 36, stats.depth.delivered);   // 4904
  Put32(request + 76, stats.out_of_sync);       // 4984
  Put32(request + 80, stats.overflows);         // 4988
  Put32(request + 88, stats.restarts);          // 4996
  Put32(request + 96, stats.color.failed);      // 4948
  Put32(request + 100, stats.depth.failed);     // 4908
  Put32(request + 128, stats.color.no_buffer);  // 4952
  Put32(request + 132, stats.depth.no_buffer);  // 4912
  Put32(request + 136, stats.color.starts);     // 4956
  Put32(request + 140, stats.depth.starts);     // 4916
  Put32(request + 144, stats.color.middles);    // 4960
  Put32(request + 148, stats.depth.middles);    // 4920
  Put32(request + 152, stats.color.ends);       // 4964
  Put32(request + 156, stats.depth.ends);       // 4924
  // +84 (4992) and the u16 at +92 (5000) stay 0.
}

// Code 37: three copies into the request, each as long as the word the title
// left where it goes (0x8014CFB0-0x8014CFDC): ctx+4900 to +4, ctx+4940 to
// +44, ctx+4980 to +84. The kernel trusts the lengths; here a copy stops at
// the end of the counters and of the request.
constexpr size_t kCode37RequestBytes = 124;
inline void WriteCode37(const Image& image, uint8_t* request,
                        size_t request_bytes) {
  constexpr std::array<std::pair<size_t, size_t>, 3> kCopies = {
      {{4, 0}, {44, 40}, {84, 80}}};
  for (const auto& [to, from] : kCopies) {
    if (to + 4 > request_bytes) {
      break;
    }
    const uint8_t* p = request + to;
    const size_t length = size_t(p[0]) << 24 | size_t(p[1]) << 16 |
                          size_t(p[2]) << 8 | p[3];
    const size_t copy = std::min({length, kImageBytes - from,
                                  request_bytes - to});
    std::memcpy(request + to, image.data() + from, copy);
  }
}

}  // namespace kinect_stats
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_STATS_H_
