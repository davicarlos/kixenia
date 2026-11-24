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

// Lógica do laço de escopos do __C_specific_handler (kernel 1888, 0x8006FE98),
// sem tocar na memória do convidado: os filtros e os finalizadores são
// chamados por callbacks (no emulador serão chamadas reentrantes do convidado).
struct DispatchResult {
  Disposition disposition;
  // Verdadeiro quando um filtro pediu para desenrolar até `jump_target`.
  bool unwind_to_target;
  uint32_t jump_target;
};

struct DispatchCallbacks {
  // Devolve o resultado do filtro do escopo (negativo, 0 ou positivo).
  std::function<int32_t(const ScopeEntry&)> run_filter;
  // Roda o finalizador do escopo; `control_pc` é o novo ControlPc.
  std::function<void(const ScopeEntry&, uint32_t control_pc)> run_finalizer;
};

inline DispatchResult DispatchScopes(const std::vector<ScopeEntry>& scopes,
                                     uint32_t control_pc,
                                     uint32_t exception_flags,
                                     uint32_t target_ip,
                                     const DispatchCallbacks& cb) {
  if (!IsUnwinding(exception_flags)) {
    for (const auto& e : scopes) {
      if (!ScopeHandlesDispatch(e, control_pc)) continue;
      switch (ClassifyFilterResult(cb.run_filter(e))) {
        case FilterAction::kContinueExecution:
          return {Disposition::kContinueExecution, false, 0};
        case FilterAction::kUnwindToTarget:
          return {Disposition::kContinueSearch, true, e.jump_target};
        case FilterAction::kNextScope:
          break;
      }
    }
    return {Disposition::kContinueSearch, false, 0};
  }
  for (const auto& e : scopes) {
    UnwindStep step = PlanUnwindStep(e, control_pc, target_ip);
    if (step.action == UnwindAction::kStop) {
      return {Disposition::kContinueSearch, false, 0};
    }
    if (step.action == UnwindAction::kTerminate) {
      cb.run_finalizer(e, step.new_control_pc);
      control_pc = step.new_control_pc;
    }
  }
  return {Disposition::kContinueSearch, false, 0};
}

}  // namespace seh
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SEH_DISPATCH_H_
