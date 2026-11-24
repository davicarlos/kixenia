/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_SEH_RTL_UNWIND_H_
#define XENIA_KERNEL_UTIL_SEH_RTL_UNWIND_H_

#include <cstdint>
#include <functional>

#include "xenia/kernel/util/pdata_lookup.h"
#include "xenia/kernel/util/seh_virtual_unwind.h"

namespace xe {
namespace kernel {
namespace util {
namespace seh {

// Núcleo do RtlUnwind (kernel 1888, 0x8006F560; o wrapper é 0x8006F9F8) como
// máquina de estados pura. Tudo o que toca o convidado (achar a função,
// desenrolar um frame, chamar o handler, levantar uma exceção) entra por
// callbacks. Começa já depois da preparação do kernel: o CONTEXT é o do
// chamador do RtlUnwind e `control_pc` é o PC dele.
constexpr uint32_t kStatusUnwindRecordMissing = 0xC0000027;  // ER criado aqui
constexpr uint32_t kStatusBadUnwindFrame = 0xC0000028;
constexpr uint32_t kStatusBadDisposition = 0xC0000026;
constexpr uint32_t kStatusNoFunction = 0xC00000FF;

struct ExceptionRecord {
  uint32_t code = 0;
  uint32_t flags = 0;
  uint32_t address = 0;
};

struct DispatcherContext {
  uint32_t control_pc;
  PdataEntry entry;
  uint32_t entry_address;  // endereço da entrada no .pdata (guest)
  uint32_t establisher_frame;
};

struct FoundFunction {
  PdataEntry entry;
  uint32_t address;
};

struct RtlUnwindEnv {
  uint32_t stack_low;
  uint32_t stack_high;
  std::function<bool(uint32_t pc, FoundFunction* out)> lookup;
  // Desenrola um frame (RtlVirtualUnwind). `found` nulo = sem entrada.
  // Devolve o NextPc, ou false se o desenrolar não é suportado; `wrote` diz
  // se `in_function` e `frame` foram gravados.
  std::function<bool(uint32_t pc, const FoundFunction* found, UnwindContext& ctx,
                     uint32_t* next_pc, bool* in_function, uint32_t* frame,
                     bool* wrote)>
      virtual_unwind;
  // Chama o handler guest do frame; devolve a disposição.
  std::function<int32_t(const ExceptionRecord& er, uint32_t frame,
                        UnwindContext& ctx, const DispatcherContext& dc)>
      call_handler;
  // RtlRaiseException sobre um registro de erro (0xC0000028/26/FF).
  std::function<void(uint32_t status)> raise_status;
};

enum class RtlUnwindAction {
  kContinueAtTarget,  // o frame alvo foi atingido: restaura `ctx` (salta)
  kRaiseUnhandled,    // NtRaiseException(er, ctx, 0)
  kUnsupported,       // o desenrolar de um frame não é suportado
};

struct RtlUnwindOutcome {
  RtlUnwindAction action = RtlUnwindAction::kUnsupported;
  ExceptionRecord er;
  UnwindContext ctx{};
};

inline RtlUnwindOutcome RtlUnwindCore(uint32_t target_frame, uint32_t target_ip,
                                      const ExceptionRecord* er_in,
                                      uint32_t return_value,
                                      UnwindContext ctx, uint32_t control_pc,
                                      const RtlUnwindEnv& env) {
  RtlUnwindOutcome out;
  ctx.iar = target_ip;  // 0x8006F5C4
  ExceptionRecord er;
  if (er_in) {
    er = *er_in;
  } else {  // 0x8006F5CC
    er.code = kStatusUnwindRecordMissing;
    er.flags = 0;
    er.address = control_pc;
  }
  uint32_t flags = 0x2;  // r25 = UNWINDING
  if (target_frame == 0) er.flags |= 0x4;

  uint32_t pc = control_pc;
  // [sp+84]: só é gravado por RtlVirtualUnwind; o valor inicial é lixo.
  uint32_t frame = uint32_t(ctx.gpr[1]);
  bool in_function = false;

  for (uint32_t guard = 0; guard < 100000; ++guard) {
    FoundFunction found{};
    uint32_t next_pc = pc;
    bool wrote = false;
    bool update_pc = true;  // 0x8006F7E4 (r28 = r24) ou 0x8006F7E8 (não)

    if (!env.lookup(pc, &found)) {  // 0x8006F614 -> 0x8006F7B4
      if (!env.virtual_unwind(pc, nullptr, ctx, &next_pc, &in_function, &frame,
                              &wrote)) {
        return out;
      }
      if (next_pc == pc) env.raise_status(kStatusNoFunction);
    } else {
      // O frame é calculado numa cópia; o CONTEXT real só avança abaixo.
      UnwindContext copy = ctx;
      if (!env.virtual_unwind(pc, &found, copy, &next_pc, &in_function, &frame,
                              &wrote)) {
        return out;
      }
      if (frame < env.stack_low || frame > env.stack_high ||
          (target_frame != 0 && target_frame < frame) || (frame & 7)) {
        env.raise_status(kStatusBadUnwindFrame);  // 0x8006F790
        update_pc = false;
      } else if ((found.entry.word1 & 0xC0000000u) == 0xC0000000u &&
                 in_function) {
        // 0x8006F698: chama o handler.
        DispatcherContext dc{pc, found.entry, found.address, frame};
        for (uint32_t again = 0; again < 64; ++again) {
          ctx.gpr[3] = return_value;
          if (frame == target_frame) flags |= 0x20;
          er.flags = flags;
          const int32_t disposition = env.call_handler(er, frame, ctx, dc);
          flags &= ~0x60u;
          if (disposition == 3) {  // COLLIDED (0x8006F714)
            flags |= 0x40;
            pc = dc.control_pc;
            frame = dc.establisher_frame;
            ctx.iar = target_ip;
            continue;
          }
          if (disposition == 1) {
            if (frame != target_frame) {
              if (!env.virtual_unwind(pc, &found, ctx, &next_pc, &in_function,
                                      &frame, &wrote)) {
                return out;
              }
            } else {
              update_pc = false;
            }
          } else {
            env.raise_status(kStatusBadDisposition);
            update_pc = false;
          }
          break;
        }
      } else if (frame != target_frame) {  // 0x8006F768: sem handler
        if (!env.virtual_unwind(pc, &found, ctx, &next_pc, &in_function,
                                &frame, &wrote)) {
          return out;
        }
      } else {
        update_pc = false;
      }
    }
    if (update_pc) pc = next_pc;
    // 0x8006F7E4: continua enquanto o frame está abaixo do topo e não é o alvo.
    if (!(frame < env.stack_high && frame != target_frame)) break;
  }

  out.er = er;
  if (frame == target_frame) {  // 0x8006F800
    ctx.gpr[3] = return_value;
    out.action = RtlUnwindAction::kContinueAtTarget;
  } else {
    out.action = RtlUnwindAction::kRaiseUnhandled;
  }
  out.ctx = ctx;
  return out;
}

}  // namespace seh
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SEH_RTL_UNWIND_H_
