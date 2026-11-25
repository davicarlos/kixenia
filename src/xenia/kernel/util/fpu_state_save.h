/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_FPU_STATE_SAVE_H_
#define XENIA_KERNEL_UTIL_FPU_STATE_SAVE_H_

#include <cstdint>
#include <cstring>

namespace xe {
namespace kernel {
namespace util {

// KeSaveFloatingPointState / KeRestoreFloatingPointState (kernel 17559,
// 0x8007599C e 0x80075970), sem argumentos.
//   Save: se a FPU tem dono (KPCR+0x10 != -1, isto é, fora da região), grava
//     f0..f31 e o FPSCR do dono na KTHREAD (+0x988 e +0x980, rotina
//     0x80075A38); marca a região (byte KPCR+0xA = 1), troca o dono pelo
//     pseudo-dono do processador e faz mtfsf 0xFF com f0 = 0.0 (0x800759E0..F0):
//     FPSCR = 0 e f0 = 0.0. Um Save aninhado não regrava o estado da thread.
//   Restore: desmarca a região e tira o dono; no próximo uso de FP a thread
//     recarrega f0..f31 e o FPSCR da KTHREAD. Sem contador: um Restore fecha.
struct FpuSaveState {
  bool in_region = false;
  double saved_f[32] = {};
  uint64_t saved_fpscr = 0;
};

inline void FpuSave(FpuSaveState& state, double f[32], uint32_t& fpscr) {
  if (!state.in_region) {
    std::memcpy(state.saved_f, f, sizeof(state.saved_f));
    state.saved_fpscr = fpscr;
  }
  state.in_region = true;
  f[0] = 0.0;
  fpscr = 0;
}

inline void FpuRestore(FpuSaveState& state, double f[32], uint32_t& fpscr) {
  std::memcpy(f, state.saved_f, sizeof(state.saved_f));
  fpscr = static_cast<uint32_t>(state.saved_fpscr);
  state.in_region = false;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_FPU_STATE_SAVE_H_
