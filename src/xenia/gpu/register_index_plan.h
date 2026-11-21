/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_GPU_REGISTER_INDEX_PLAN_H_
#define XENIA_GPU_REGISTER_INDEX_PLAN_H_

#include <cstddef>
#include <cstdint>

namespace xe {
namespace gpu {

// Whether a register index read from the ring is inside the register file. The
// PM4 REG_TO_MEM, WAIT_REG_MEM and COND_WRITE packets read the register at an
// index that is a whole dword of the ring, and only asserted that it was in the
// file, which is gone from a release build: an index like 0xFFFFFFF0 read the
// host's memory far past the array.
inline bool IsValidRegisterIndex(uint32_t index, size_t register_count) {
  return index < register_count;
}

}  // namespace gpu
}  // namespace xe

#endif  // XENIA_GPU_REGISTER_INDEX_PLAN_H_
