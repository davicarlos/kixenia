/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_NUI_CAM_REQUEST_H_
#define XENIA_KERNEL_UTIL_NUI_CAM_REQUEST_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Os wrappers de câmera do xam (ex.: XamNuiGetTrueColorInfo, xam 17559
// 0x816F9B38) mandam um pedido ao PsCamDeviceRequest do kernel e devolvem 0
// para status >= 0, senão status | 0x10000000 (0x816F9B6C..74). Sem câmera o
// kernel dá STATUS_DEVICE_NOT_CONNECTED (0xC000009D).
constexpr uint32_t kCamStatusDeviceNotConnected = 0xC000009D;

inline uint32_t NuiCamRequestResult(uint32_t status) {
  return (status & 0x80000000u) ? (status | 0x10000000u) : 0u;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_NUI_CAM_REQUEST_H_
