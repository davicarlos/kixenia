/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_DEVICE_SELECTOR_FLAGS_H_
#define XENIA_KERNEL_UTIL_DEVICE_SELECTOR_FLAGS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Validação comum de XamShowDeviceSelectorUI / XamShowNuiDeviceSelectorUI
// (xam 17559, 0x816C5200..2C): usuário >= 4 e != 0xFF, flags & 0x84100008,
// ponteiro do dispositivo nulo ou overlapped nulo dão 87.
constexpr uint32_t kDeviceSelectorInvalidFlags = 0x84100008;

inline bool DeviceSelectorFlagsValid(uint32_t content_flags) {
  return (content_flags & kDeviceSelectorInvalidFlags) == 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_DEVICE_SELECTOR_FLAGS_H_
