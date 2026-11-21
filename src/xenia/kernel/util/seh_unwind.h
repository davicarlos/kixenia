/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_SEH_UNWIND_H_
#define XENIA_KERNEL_UTIL_SEH_UNWIND_H_

#include <cstdint>

#include "xenia/kernel/util/seh_scope_table.h"

namespace xe {
namespace kernel {
namespace util {
namespace seh {

// Lógica do RtlUnwind lida do kernel 1888. RtlUnwind (0x8006F9F8) é um embrulho
// que chama a rotina interna 0x8006F560 com o CONTEXT em pilha + 80.
//
// Entrada: (TargetFrame, TargetIp, ExceptionRecord, ReturnValue). A rotina
// grava TargetIp em CONTEXT+8 (o campo que o __C_specific_handler lê como
// alvo) e ReturnValue em CONTEXT+0x30 (r3). Sem registro, cria um com código
// STATUS_UNWIND. Flags: começa com UNWINDING (2); sem TargetFrame soma
// EXIT_UNWIND (4); no frame do alvo soma TARGET_UNWIND (0x20) só durante a
// chamada do handler.

constexpr uint32_t kStatusUnwind = 0xC0000027;
constexpr uint32_t kStatusBadStack = 0xC0000028;
constexpr uint32_t kStatusInvalidDisposition = 0xC0000026;
constexpr uint32_t kStatusBadFunctionTable = 0xC00000FF;

inline uint32_t InitialUnwindFlags(uint32_t target_frame) {
  return kFlagUnwinding | (target_frame == 0 ? kFlagExitUnwind : 0u);
}

enum class FrameCheck { kOk, kBadStack };

// Frame devolvido pelo desenrolar virtual: precisa estar dentro dos limites da
// pilha, alinhado em 8 e não passar do alvo (quando há alvo).
inline FrameCheck CheckUnwoundFrame(uint32_t frame, uint32_t stack_low,
                                    uint32_t stack_high,
                                    uint32_t target_frame) {
  if (frame < stack_low || frame > stack_high) return FrameCheck::kBadStack;
  if (target_frame != 0 && target_frame < frame) return FrameCheck::kBadStack;
  if ((frame & 7) != 0) return FrameCheck::kBadStack;
  return FrameCheck::kOk;
}

// A função tem handler se os 2 bits altos da segunda palavra do .pdata forem
// 0xC0000000 e o desenrolar virtual reportar handler.
inline bool FunctionHasHandler(uint32_t pdata_word1, bool virtual_unwind_has) {
  return (pdata_word1 & 0xC0000000u) == 0xC0000000u && virtual_unwind_has;
}

enum class HandlerOutcome {
  kContinueSearch,    // 1: segue para o próximo frame
  kCollidedUnwind,    // 3: soma COLLIDED (0x40) e reinicia do despachante
  kInvalidDisposition // qualquer outro: STATUS_INVALID_DISPOSITION
};

inline HandlerOutcome ClassifyUnwindDisposition(uint32_t disposition) {
  if (disposition == 1) return HandlerOutcome::kContinueSearch;
  if (disposition == 3) return HandlerOutcome::kCollidedUnwind;
  return HandlerOutcome::kInvalidDisposition;
}

// Depois de tratar o frame: terminou quando o frame é o alvo.
inline bool UnwindReachedTarget(uint32_t frame, uint32_t target_frame) {
  return target_frame != 0 && frame == target_frame;
}

}  // namespace seh
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SEH_UNWIND_H_
