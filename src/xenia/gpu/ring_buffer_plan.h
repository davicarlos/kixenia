/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_GPU_RING_BUFFER_PLAN_H_
#define XENIA_GPU_RING_BUFFER_PLAN_H_

#include <cstdint>

namespace xe {
namespace gpu {

// The primary ring buffer a title sets up with VdInitializeRingBuffer: a
// physical address and the log2 of its size in quadwords. Both are the title's,
// and the buffer was zeroed with 1 << (size_log2 + 3) bytes from that address
// with no look at either: a log2 of 26 or more zeroed over the end of the 512
// MiB the physical view has (and 29 or more shifted by 32 or more, which is
// undefined), and an address near the end of the view zeroed past it.
struct RingBufferPlan {
  bool ok;
  uint32_t size_bytes;
};

constexpr uint64_t kPhysicalViewSize = 0x20000000;

// Only the hard limits: the buffer is inside the physical view, whose
// addresses are masked to it as TranslatePhysical does.
inline RingBufferPlan PlanPrimaryRingBuffer(
    uint32_t ptr, uint32_t size_log2,
    uint64_t physical_size = kPhysicalViewSize) {
  // The size has to be 1 << (size_log2 + 3) in 32 bits at the very least.
  if (size_log2 > 28) {
    return {false, 0};
  }
  const uint64_t size = uint64_t(1) << (size_log2 + 3);
  const uint64_t start = ptr & (kPhysicalViewSize - 1);
  if (size > physical_size || start + size > physical_size) {
    return {false, 0};
  }
  return {true, static_cast<uint32_t>(size)};
}

}  // namespace gpu
}  // namespace xe

#endif  // XENIA_GPU_RING_BUFFER_PLAN_H_
