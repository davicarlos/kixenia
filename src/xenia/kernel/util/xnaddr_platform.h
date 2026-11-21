/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XNADDR_PLATFORM_H_
#define XENIA_KERNEL_UTIL_XNADDR_PLATFORM_H_

#include <cstddef>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// What XNetGetXnAddrPlatform takes out of an XNADDR, as xam 17559 does it
// (thunk 0x81741358, which has no body of its own): the platform is the byte at
// +0x20 (inside abOnline), and an XNADDR with no ethernet address (abEnet, 6
// bytes at +0xA) is not one: WSAEINVAL. The output is written 0 first.
constexpr size_t kXnAddrEnetOffset = 0xA;
constexpr size_t kXnAddrPlatformOffset = 0x20;
constexpr size_t kXnAddrSize = 0x24;
constexpr uint32_t kWsaEInval = 0x2726;

inline uint32_t XNetPlatformFromXnAddr(const uint8_t* xnaddr,
                                       uint32_t* platform) {
  *platform = 0;
  bool any_enet = false;
  for (size_t i = 0; i < 6; ++i) {
    any_enet |= xnaddr[kXnAddrEnetOffset + i] != 0;
  }
  if (!any_enet) {
    return kWsaEInval;
  }
  *platform = xnaddr[kXnAddrPlatformOffset];
  return 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XNADDR_PLATFORM_H_
