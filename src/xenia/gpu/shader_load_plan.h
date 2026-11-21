/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_GPU_SHADER_LOAD_PLAN_H_
#define XENIA_GPU_SHADER_LOAD_PLAN_H_

#include <cstdint>

namespace xe {
namespace gpu {

// Checks for the PM4 packets that load a shader: IM_LOAD_IMMEDIATE has the
// ucode in the packet and IM_LOAD reads it from physical memory. The size in
// dwords is 16 bits of the ring (up to 256 KiB), and only asserts compared it
// with the packet or the ring, so one that was longer than its packet read the
// ring and what is past it into the shader, and moved the read position past
// the end of the ring.

// Whether the immediate load is consistent: a shader type that is a vertex or
// a pixel shader, the ucode in the packet (|count| dwords with the 2 before
// it), and in the ring without going past its end (|contiguous_bytes_left|
// from the read position).
inline bool IsValidImLoadImmediate(uint32_t shader_type, uint32_t count,
                                   uint32_t size_dwords,
                                   uint64_t contiguous_bytes_left) {
  if (shader_type > 1) {
    return false;
  }
  // count - 2 in 32 bits was 0xFFFFFFFF for a count of 1.
  if (count < 2 || size_dwords > count - 2) {
    return false;
  }
  return uint64_t(size_dwords) * 4 <= contiguous_bytes_left;
}

constexpr uint64_t kPhysicalViewBytes = 0x20000000;

// Whether |size_bytes| from the physical address |addr| (masked to the view as
// TranslatePhysical does) end inside the 512 MiB the view has.
inline bool IsPhysicalRangeInView(uint32_t addr, uint64_t size_bytes) {
  return uint64_t(addr & (kPhysicalViewBytes - 1)) + size_bytes <=
         kPhysicalViewBytes;
}

}  // namespace gpu
}  // namespace xe

#endif  // XENIA_GPU_SHADER_LOAD_PLAN_H_
