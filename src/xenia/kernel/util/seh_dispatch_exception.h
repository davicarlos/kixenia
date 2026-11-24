/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_SEH_DISPATCH_EXCEPTION_H_
#define XENIA_KERNEL_UTIL_SEH_DISPATCH_EXCEPTION_H_

#include <algorithm>
#include <cstdint>
#include <functional>

#include "xenia/kernel/util/seh_rtl_unwind.h"

namespace xe {
namespace kernel {
namespace util {
namespace seh {

// Primeira fase do despachante de exceções (kernel 1888, 0x8006F838), pura. A
// segunda fase (o desenrolar) é o RtlUnwind, que um handler chama.
constexpr uint32_t kStatusNoncontinuable = 0xC0000025;
constexpr uint32_t kExceptionNoncontinuable = 0x1;
constexpr uint32_t kExceptionStackInvalid = 0x8;
constexpr uint32_t kExceptionNested = 0x10;

struct DispatchExceptionEnv {
  uint32_t stack_low;
  uint32_t stack_high;
  std::function<bool(uint32_t pc, FoundFunction* out)> lookup;
  // Igual ao de RtlUnwindEnv: desenrola um frame na cópia do CONTEXT.
  std::function<bool(uint32_t pc, const FoundFunction* found, UnwindContext& ctx,
                     uint32_t* next_pc, bool* in_function, uint32_t* frame,
                     bool* wrote)>
      virtual_unwind;
  // Chama o handler do frame com o CONTEXT ORIGINAL. O handler pode alterar
  // o registro (flags) e o contexto; `dc.establisher_frame` volta como o
  // handler o deixou.
  std::function<int32_t(ExceptionRecord& er, uint32_t frame,
                        UnwindContext& ctx, DispatcherContext& dc)>
      call_handler;
  std::function<void(uint32_t status)> raise_status;
};

enum class DispatchExceptionResult {
  kHandled,        // um handler devolveu ContinueExecution (retoma em `ctx`)
  kUnhandled,      // ninguém tratou, ou a pilha é inválida (flags |= 8)
  kUnsupported,    // um passo do desenrolar não é suportado
};

inline DispatchExceptionResult DispatchException(
    ExceptionRecord& er, UnwindContext& ctx, const DispatchExceptionEnv& env) {
  UnwindContext copy = ctx;  // a cópia só serve para calcular os frames
  uint32_t flags = er.flags & kExceptionNoncontinuable;  // r28
  uint32_t nested = 0;                                    // r26
  uint32_t pc = ctx.iar;                                  // r29
  uint32_t frame = uint32_t(ctx.gpr[1]);
  bool in_function = false;

  for (uint32_t guard = 0; guard < 100000; ++guard) {
    FoundFunction found{};
    const bool has_entry = env.lookup(pc, &found);
    uint32_t next_pc = pc;
    bool wrote = false;
    if (!env.virtual_unwind(pc, has_entry ? &found : nullptr, copy, &next_pc,
                            &in_function, &frame, &wrote)) {
      return DispatchExceptionResult::kUnsupported;
    }
    if (has_entry) {
      if (frame < env.stack_low || frame > env.stack_high || (frame & 7)) {
        er.flags |= kExceptionStackInvalid;  // 0x8006F9E0
        return DispatchExceptionResult::kUnhandled;
      }
      if ((found.entry.word1 & 0xC0000000u) == 0xC0000000u && in_function) {
        DispatcherContext dc{pc, found.entry, found.address, frame};
        er.flags = flags;
        const int32_t disposition = env.call_handler(er, frame, ctx, dc);
        flags |= er.flags & kExceptionNoncontinuable;
        if (nested == frame) {
          flags &= ~kExceptionNested;
          nested = 0;
        }
        if (disposition == 0) {  // ContinueExecution
          if (!(flags & kExceptionNoncontinuable)) {
            er.flags = flags;
            return DispatchExceptionResult::kHandled;
          }
          env.raise_status(kStatusNoncontinuable);
        } else if (disposition == 2) {  // NestedException
          flags |= kExceptionNested;
          nested = std::max(nested, dc.establisher_frame);
        } else if (disposition != 1) {  // não é ContinueSearch
          env.raise_status(kStatusBadDisposition);
        }
      }
    }
    // 0x8006F9B8: sem progresso ou fora da pilha encerra a busca.
    if (next_pc == pc) break;
    pc = next_pc;
    if (!(copy.gpr[1] < env.stack_high)) break;
  }
  er.flags = flags;
  return DispatchExceptionResult::kUnhandled;
}

}  // namespace seh
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SEH_DISPATCH_EXCEPTION_H_
