/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_SEH_VIRTUAL_UNWIND_H_
#define XENIA_KERNEL_UTIL_SEH_VIRTUAL_UNWIND_H_

#include <cstdint>
#include <functional>

#include "xenia/kernel/util/pdata_lookup.h"

namespace xe {
namespace kernel {
namespace util {
namespace seh {

// Subconjunto de RtlVirtualUnwind (kernel 1888, 0x8006F078) que está provado:
// o desenrolar de um prólogo comum, de trás para frente, e os casos sem
// entrada de função ou com `blr`. Tudo o mais devolve kUnsupported, sem
// alterar o CONTEXT: bl para thunks de milicode (classe 13, __savegprlr),
// funções de tipo .pdata diferente de 0 (varredura para frente), as classes
// 10 e 12 e o ramo de epílogo.
//
// Layout do CONTEXT (kernel 1888): GPR[n] em +24+8n, LR em +12, CR em +280,
// FPR[n] em +296+8n. Aqui os campos já estão em ordem do host.
struct UnwindContext {
  uint64_t gpr[32];
  uint32_t lr;
  uint32_t cr;
  uint64_t fpr[32];
};

struct UnwindMemory {
  std::function<uint32_t(uint32_t pc)> read_insn;
  std::function<uint32_t(uint32_t address)> read32;
  std::function<uint64_t(uint32_t address)> read64;
};

enum class VirtualUnwindStatus { kOk, kUnsupported };

struct VirtualUnwindResult {
  VirtualUnwindStatus status = VirtualUnwindStatus::kUnsupported;
  uint32_t next_pc = 0;
  // Só valem quando `outputs_written` (o kernel não os grava sem entrada).
  bool outputs_written = false;
  bool in_function = false;
  uint32_t establisher_frame = 0;
};

namespace virtual_unwind_detail {
inline int32_t Extsh(uint32_t insn) { return int16_t(insn & 0xFFFF); }
inline uint32_t Rt(uint32_t insn) { return (insn >> 21) & 31; }
inline uint32_t Ra(uint32_t insn) { return (insn >> 16) & 31; }
inline uint32_t Rb(uint32_t insn) { return (insn >> 11) & 31; }
}  // namespace virtual_unwind_detail

// `entry` nulo = a função não tem entrada no .pdata. `control_pc` é o PC do
// frame e `ctx` o contexto dele; em kOk, `ctx` fica com os registradores do
// chamador.
inline VirtualUnwindResult VirtualUnwind(uint32_t control_pc,
                                         const PdataEntry* entry,
                                         UnwindContext& ctx,
                                         const UnwindMemory& mem) {
  using namespace virtual_unwind_detail;
  VirtualUnwindResult out;

  // 0x8006F0B4: sem entrada de função, devolve LR-4 sem tocar em nada.
  if (!entry) {
    out.status = VirtualUnwindStatus::kOk;
    out.next_pc = ctx.lr - 4;
    return out;
  }

  out.outputs_written = true;
  out.establisher_frame = uint32_t(ctx.gpr[1]);
  // 0x8006F0DC: `blr` no ControlPc devolve o LR sem o -4.
  if (mem.read_insn(control_pc) == 0x4E800020) {
    out.status = VirtualUnwindStatus::kOk;
    out.in_function = false;
    out.next_pc = ctx.lr;
    return out;
  }

  // Só o tipo 0 do .pdata (word1 >> 30) tem a varredura de prólogo provada.
  if ((entry->word1 >> 30) != 0) {
    out.outputs_written = false;
    return out;
  }

  const uint32_t begin = entry->begin;
  const uint32_t prolog_end = begin + 4 * (entry->word1 & 0xFF);
  uint32_t pc;
  if (control_pc < begin || control_pc >= prolog_end) {
    out.in_function = true;
    pc = prolog_end - 4;
  } else {
    out.in_function = false;
    pc = control_pc - 4;
  }

  UnwindContext work = ctx;
  uint32_t establisher = out.establisher_frame;
  uint32_t next_pc = 0;
  bool seen_mflr = false;
  bool seen_stwu = false;

  // Laço de 0x8006F1EC: de `pc` para baixo, até o início da função.
  for (; pc >= begin && pc < prolog_end; pc -= 4) {
    const uint32_t insn = mem.read_insn(pc);
    const uint32_t op = insn >> 26;
    const uint32_t rt = Rt(insn);
    const uint32_t ra = Ra(insn);
    const uint32_t ea_base = uint32_t(work.gpr[ra]);
    const uint32_t ea = uint32_t(int64_t(ea_base) + Extsh(insn));
    const bool base_ok = ra == 1 || ra == 12;

    if ((insn & 0xFC1FFFFF) == 0x7C0802A6) {  // mflr rT (classe 1)
      work.lr = uint32_t(work.gpr[rt]);
      if (!seen_mflr) {
        next_pc = work.lr - 4;
        seen_mflr = true;
      } else {
        next_pc += 4;
      }
    } else if ((insn & 0xFC1FFFFF) == 0x7C000026) {  // mfcr rT (classe 2)
      work.cr = uint32_t(work.gpr[rt]);
    } else if (op == 62 && (insn & 3) == 0 && base_ok) {  // std (classe 3)
      work.gpr[rt] = mem.read64(ea);
    } else if (op == 36 && base_ok) {  // stw (classe 4)
      work.gpr[rt] = mem.read32(ea);
    } else if ((insn & 0xFFFF0000) == 0x94210000) {  // stwu r1,-N(r1)
      work.gpr[1] = mem.read32(uint32_t(work.gpr[1]));
      if (!seen_stwu) {
        seen_stwu = true;
        establisher = uint32_t(work.gpr[1]);
      }
    } else if (op == 54 && base_ok) {  // stfd (classe 7)
      work.fpr[rt] = mem.read64(ea);
    } else if (op == 31 && ((insn >> 1) & 0x3FF) == 444 && (insn & 1) == 0 &&
               rt == Rb(insn)) {  // mr rA,rS (classe 8): or rA,rS,rS
      work.gpr[ra] = work.gpr[rt];
    } else if (op == 18 && (insn & 1)) {
      // bl: pode ser um thunk de milicode (classe 13), que não está provado.
      out.outputs_written = false;
      return out;
    }
  }

  // Sem mflr no prólogo não se sabe de onde o kernel tira o NextPc (r21 não
  // foi lido): não se inventa.
  if (!seen_mflr) {
    out.outputs_written = false;
    return out;
  }

  ctx = work;
  out.status = VirtualUnwindStatus::kOk;
  out.next_pc = next_pc;
  out.establisher_frame = establisher;
  return out;
}

}  // namespace seh
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SEH_VIRTUAL_UNWIND_H_
