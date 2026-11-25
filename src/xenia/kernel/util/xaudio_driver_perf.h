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

// XAudioQueryDriverPerformance(out, tipo) (kernel 17559, 0x8012FCF8 ->
// 0x8012FA90; 1888 0x800C9468) zera 48 bytes (6 qwords) da saída; com o tipo
// 0..4 (0..3 no 1888) preenche qwords a partir dos contadores do driver, que
// aqui não existem (sem atividade ficam 0). Para qualquer tipo termina gravando
// em +32 o qword KeQueryPerformanceFrequency() (17559 0x8012FCDC/E0; 1888
// 0x800C9654/58).
constexpr uint32_t kXAudioDriverPerformanceSize = 48;
constexpr uint32_t kXAudioDriverPerformanceFrequencyOffset = 32;

inline void FillXAudioDriverPerformance(void* out, uint64_t frequency) {
  auto bytes = static_cast<uint8_t*>(out);
  std::memset(bytes, 0, kXAudioDriverPerformanceSize);
  for (int i = 0; i < 8; ++i) {
    bytes[kXAudioDriverPerformanceFrequencyOffset + i] =
        static_cast<uint8_t>(frequency >> (56 - 8 * i));
  }
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XAUDIO_DRIVER_PERF_H_
