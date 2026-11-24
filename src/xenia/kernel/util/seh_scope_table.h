/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_SEH_SCOPE_TABLE_H_
#define XENIA_KERNEL_UTIL_SEH_SCOPE_TABLE_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Tabela de escopos do __C_specific_handler, lida do kernel 1888
// (0x8006FE98). Em [BeginAddress - 4] da função fica um PONTEIRO para a
// tabela { uint32 count; entradas[count] } (entradas a partir de +4), cada
// entrada com 16 bytes: { Begin, End, Handler (filtro ou finally),
// JumpTarget }. Begin e End são absolutos e comparados sem sinal.
// JumpTarget == 0 marca um __finally; senão é um __except.
namespace seh {

constexpr uint32_t kFlagUnwinding = 0x2;
constexpr uint32_t kFlagExitUnwind = 0x4;
constexpr uint32_t kFlagTargetUnwind = 0x20;
constexpr uint32_t kFlagCollided = 0x40;
// O kernel testa ExceptionFlags & 0x66 para escolher a fase de desenrolar.
constexpr uint32_t kUnwindMask =
    kFlagUnwinding | kFlagExitUnwind | kFlagTargetUnwind | kFlagCollided;

inline bool IsUnwinding(uint32_t exception_flags) {
  return (exception_flags & kUnwindMask) != 0;
}

struct ScopeEntry {
  uint32_t begin;
  uint32_t end;
  uint32_t handler;
  uint32_t jump_target;
};

// Retorno do __C_specific_handler.
enum class Disposition : uint32_t {
  kContinueExecution = 0,
  kContinueSearch = 1,
};

// Primeira fase (sem flags de desenrolar): o escopo vale se Begin <= pc < End
// e tiver JumpTarget (um __finally é ignorado nesta fase).
inline bool ScopeHandlesDispatch(const ScopeEntry& e, uint32_t pc) {
  return pc >= e.begin && pc < e.end && e.jump_target != 0;
}

// Resultado do filtro: negativo = continuar a execução (handler retorna 0 sem
// desenrolar), zero = procurar no próximo escopo, positivo = desenrolar até o
// JumpTarget.
enum class FilterAction { kContinueExecution, kNextScope, kUnwindToTarget };

inline FilterAction ClassifyFilterResult(int32_t result) {
  if (result < 0) return FilterAction::kContinueExecution;
  if (result == 0) return FilterAction::kNextScope;
  return FilterAction::kUnwindToTarget;
}

// Fase de desenrolar: o que fazer com um escopo.
enum class UnwindAction {
  kSkip,       // o pc não está no escopo
  kStop,       // o alvo do desenrolar está neste escopo: devolve 1 sem rodar
  kTerminate,  // roda o handler de finalização (abnormal termination = 1)
};

struct UnwindStep {
  UnwindAction action;
  // Para kTerminate: novo ControlPc do DispatcherContext (End + 4).
  uint32_t new_control_pc;
};

// `target_ip` é o campo em +8 do CONTEXT recebido (o kernel o lê em r29).
// Nota: o limite superior do alvo é inclusivo (target <= End), como no kernel.
inline UnwindStep PlanUnwindStep(const ScopeEntry& e, uint32_t pc,
                                 uint32_t target_ip) {
  if (pc < e.begin || pc >= e.end) {
    return {UnwindAction::kSkip, 0};
  }
  const bool target_in_range = target_ip >= e.begin && target_ip <= e.end;
  if (target_in_range) {
    return {UnwindAction::kStop, 0};
  }
  if (e.jump_target == 0) {
    return {UnwindAction::kTerminate, e.end + 4};
  }
  if (target_ip == e.jump_target) {
    return {UnwindAction::kStop, 0};
  }
  return {UnwindAction::kSkip, 0};
}

}  // namespace seh
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SEH_SCOPE_TABLE_H_
