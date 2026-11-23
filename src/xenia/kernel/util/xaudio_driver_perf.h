/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XAUDIO_DRIVER_PERF_H_
#define XENIA_KERNEL_UTIL_XAUDIO_DRIVER_PERF_H_

#include <cstdint>
#include <cstring>

namespace xe {
namespace kernel {
namespace util {

// XAudioQueryDriverPerformance(out, tipo) (kernel 1888, thunk 0x800C9670 ->
// 0x800C9468) começa zerando 48 bytes (12 dwords) da saída. Com o tipo 0..3 o
// kernel preenche 6 qwords a partir dos contadores do driver, que aqui não
// existem; sem atividade (contagem 0) esses campos ficam zerados.
constexpr uint32_t kXAudioDriverPerformanceSize = 48;

inline void ClearXAudioDriverPerformance(void* out) {
  std::memset(out, 0, kXAudioDriverPerformanceSize);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XAUDIO_DRIVER_PERF_H_
