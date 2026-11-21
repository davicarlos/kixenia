/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_CHECKED_ROUND_UP_H_
#define XENIA_KERNEL_UTIL_CHECKED_ROUND_UP_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// xe::round_up in 32 bits wraps around: round_up(0xFFFFF001, 0x1000) is 0. A
// size from a title rounded that way became 0, and 0 is one page: NtFreeVirtualMemory
// decommitted a page and said so, MmAllocatePhysicalMemoryEx gave a page for a
// request of nearly 4 GiB, and NtAllocateEncryptedMemory passed its 16 MiB
// limit by being rounded to 0 first.
//
// Rounds |value| up to a multiple of |multiple| and says whether the result fits
// in 32 bits. A value of 0 is one multiple, as xe::round_up gives it, unless
// |zero_is_one_multiple| is false.
inline bool RoundUpChecked(uint32_t value, uint32_t multiple, uint32_t* out,
                           bool zero_is_one_multiple = true) {
  if (!multiple) {
    return false;
  }
  if (!value) {
    *out = zero_is_one_multiple ? multiple : 0;
    return true;
  }
  const uint64_t rounded =
      (uint64_t(value) + multiple - 1) / multiple * uint64_t(multiple);
  if (rounded > UINT32_MAX) {
    return false;
  }
  *out = static_cast<uint32_t>(rounded);
  return true;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_CHECKED_ROUND_UP_H_
