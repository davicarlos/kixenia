/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_SEH_DISPATCH_H_
#define XENIA_KERNEL_UTIL_SEH_DISPATCH_H_

#include <cstdint>
#include <functional>
#include <vector>

#include "xenia/kernel/util/seh_scope_table.h"

namespace xe {
namespace kernel {
namespace util {
namespace seh {

// Lógica do laço de escopos do __C_specific_handler (kernel 1888,
// 0x8006FE98), sem tocar na memória do convidado: os filtros, os finalizadores
// e o RtlUnwind entram por callbacks. O ControlPc comparado em todos os
// escopos é o original; só o DispatcherContext.ControlPc recebe End+4 depois
// de cada finalizador (0x8006FFC0).
struct DispatchResult {
  Disposition disposition;
  // Novo DispatcherContext.ControlPc, quando um finalizador rodou.
  bool control_pc_changed;
  uint32_t new_control_pc;
};

struct DispatchCallbacks {
  // Resultado do filtro do escopo (negativo, 0 ou positivo).
  std::function<int32_t(const ScopeEntry&)> run_filter;
  // Roda o finalizador do escopo (abnormal termination = 1).
  std::function<void(const ScopeEntry&)> run_finalizer;
  // Filtro positivo: RtlUnwind(frame, JumpTarget, ...). Devolve true se o
  // desenrolar saltou (o kernel não volta); falso, o laço continua.
  std::function<bool(const ScopeEntry&)> unwind_to;
};

inline DispatchResult DispatchScopes(const std::vector<ScopeEntry>& scopes,
                                     uint32_t control_pc,
                                     uint32_t exception_flags,
                                     uint32_t target_ip,
                                     const DispatchCallbacks& cb) {
  DispatchResult result{Disposition::kContinueSearch, false, 0};
  if (!IsUnwinding(exception_flags)) {
    for (const auto& e : scopes) {
      if (!ScopeHandlesDispatch(e, control_pc)) continue;
      switch (ClassifyFilterResult(cb.run_filter(e))) {
        case FilterAction::kContinueExecution:
          return {Disposition::kContinueExecution, false, 0};
        case FilterAction::kUnwindToTarget:
          if (cb.unwind_to(e)) return result;
          break;
        case FilterAction::kNextScope:
          break;
      }
    }
    return result;
  }
  for (const auto& e : scopes) {
    UnwindStep step = PlanUnwindStep(e, control_pc, target_ip);
    if (step.action == UnwindAction::kStop) {
      return result;
    }
    if (step.action == UnwindAction::kTerminate) {
      cb.run_finalizer(e);
      result.control_pc_changed = true;
      result.new_control_pc = step.new_control_pc;
    }
  }
  return result;
}

}  // namespace seh
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SEH_DISPATCH_H_
