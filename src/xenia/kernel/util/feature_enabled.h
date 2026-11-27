/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_FEATURE_ENABLED_H_
#define XENIA_KERNEL_UTIL_FEATURE_ENABLED_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// xam 17559, XamFeatureEnabled (0x8168EEB8): feature N tests bit N-1 of
// 0x40FFFFFFFF with `sld`, which takes the low 7 bits of the shift and gives
// 0 from 64 up. So features 1..32 and 39 are on, 0 is off, and the count
// wraps every 128.
constexpr uint32_t FeatureEnabled(uint32_t feature) {
  constexpr uint64_t kMask = 0x40FFFFFFFFull;
  const uint32_t shift = (feature - 1) & 0x7F;
  if (shift >= 64) {
    return 0;
  }
  return ((uint64_t{1} << shift) & kMask) ? 1 : 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_FEATURE_ENABLED_H_
