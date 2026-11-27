/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_PPC_ARG_SLOTS_H_
#define XENIA_KERNEL_UTIL_PPC_ARG_SLOTS_H_

#include <cstddef>

namespace xe {
namespace kernel {
namespace util {

// Onde chega cada argumento de um export, como no xam 17559: todo argumento
// ocupa a próxima vaga de GPR (r3, r4, ...), mesmo um float; os floats e
// doubles vêm de f1, f2, ... na ordem em que aparecem. Provas: o xam chama
// XamFitnessConvertFloatMetToByteMet (0x8168F5B0) com o float em f1 e a
// saída em r4 (0x8193E674); XamNuiCameraAdjustTilt (0x816FA338) lê flags de
// r3 e os floats de f1 e f2; XamNuiCameraElevationAutoTilt (0x816FA3B8) e
// XamVoiceSetMicArrayBeamAngle (0x816FBD60) leem f1.
struct ArgSlot {
  bool is_float;
  int reg;  // número do GPR (3..10) ou do FPR (1..13).
};

// Registrador do n-ésimo argumento float (0 = primeiro).
constexpr int FloatArgRegister(int float_index) { return 1 + float_index; }

// Registrador do argumento inteiro na vaga `ordinal` (0 = r3).
constexpr int GprArgRegister(int ordinal) { return 3 + ordinal; }

// Preenche out[i] para os n argumentos descritos por is_float[i].
constexpr void ComputeArgSlots(const bool* is_float, size_t n, ArgSlot* out) {
  int floats = 0;
  for (size_t i = 0; i < n; ++i) {
    if (is_float[i]) {
      out[i] = {true, FloatArgRegister(floats++)};
    } else {
      out[i] = {false, GprArgRegister(static_cast<int>(i))};
    }
  }
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_PPC_ARG_SLOTS_H_
