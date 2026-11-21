/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_VIDEO_FLAGS_H_
#define XENIA_KERNEL_UTIL_VIDEO_FLAGS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// VdQueryVideoFlags, conferido no kernel 1888 (0x80095030):
//   base = cfg_ok ? ((cfg >> 16) & 0x7F) & ~0x20 : 0
//   cfg = XCONFIG_USER_VIDEO_FLAGS (categoria 3, configuração 10)
//   largura >= 1920 -> |= 4; largura >= 1024 -> |= 2; widescreen -> |= 1
inline uint32_t ComputeVideoFlags(bool cfg_ok, uint32_t cfg, uint32_t width,
                                  bool widescreen) {
  uint32_t flags = cfg_ok ? (((cfg >> 16) & 0x7Fu) & ~0x20u) : 0u;
  if (width >= 1920) flags |= 4;
  if (width >= 1024) flags |= 2;
  if (widescreen) flags |= 1;
  return flags;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_VIDEO_FLAGS_H_
