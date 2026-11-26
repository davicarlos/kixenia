/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_CONSOLE_GAME_REGION_H_
#define XENIA_KERNEL_UTIL_CONSOLE_GAME_REGION_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// ExConsoleGameRegion (ordinal 12, kernel 17559 0x801A3798) é um u16: a
// inicialização (0x800658A8) lê o XConfig seguro GAME_REGION, passa-o ao
// hypervisor e grava com sth o u16 da página do HV em 0x8E038602
// (0x80065964..70). Os 2 bytes seguintes ficam no .data zerado do kernel.
// Sem keyvault real, 0xFFFF (todas as regiões).
constexpr uint16_t kConsoleGameRegionAll = 0xFFFF;
constexpr uint32_t kConsoleGameRegionStorageSize = 4;

inline void WriteConsoleGameRegion(uint8_t* storage, uint16_t region) {
  storage[0] = static_cast<uint8_t>(region >> 8);
  storage[1] = static_cast<uint8_t>(region);
  storage[2] = 0;
  storage[3] = 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_CONSOLE_GAME_REGION_H_
