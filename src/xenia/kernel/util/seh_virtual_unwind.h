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
#include <vector>

#include "xenia/kernel/util/pdata_lookup.h"

namespace xe {
namespace kernel {
namespace util {
namespace seh {

// RtlVirtualUnwind (kernel 1888, 0x8006F078): o desenrolar de um prólogo, de
// trás para frente, por uma pilha de faixas de instruções {atual, fim, passo,
// tipo}. Tipo 2 = o prólogo da função; um `bl` para um thunk de milicode
// (__savegprlr, classe 13, 0x8006F37C) empilha o thunk (tipo 3) e o trecho
// anterior ao `bl` (tipo 1). O que não está provado devolve kUnsupported sem
// alterar o CONTEXT: .pdata de tipo 2 (varredura para frente), um `b` sem
// link para tal função (classe 14), e as classes 9 e 11 do tipo 1 (o sentido de
// r17 é contraditório nas leituras).
//
// Layout do CONTEXT (kernel 1888): GPR[n] em +24+8n, LR em +12, CR em +280,
// FPR[n] em +296+8n. Aqui os campos já estão em ordem do host.
struct UnwindContext {
  uint32_t iar;  // +8
  uint64_t gpr[32];
  uint32_t lr;
  uint32_t cr;
  uint64_t fpr[32];
};

struct UnwindMemory {
  std::function<uint32_t(uint32_t pc)> read_insn;
  std::function<uint32_t(uint32_t address)> read32;
  std::function<uint64_t(uint32_t address)> read64;
  // RtlLookupFunctionEntry: preenche a entrada que cobre `pc`, ou devolve
  // false. Pode ficar vazio (nenhuma função é achada).
  std::function<bool(uint32_t pc, PdataEntry* entry)> lookup_function;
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

enum class Class {
  kNone,
  kMflr,       // 1
  kMfcr,       // 2
  kStd,        // 3
  kStw,        // 4
  kStwuBack,   // 5 (tipos 2 e 3)
  kStwuFront,  // 6 (tipo 1)
  kStfd,       // 7
  kMr,         // 8
  kMrFront,    // 9 (tipo 1, não provado)
  kAddiFront,  // 11 (tipo 1, não provado)
  kMilicode,   // 13
  kBranchToRegion,  // 14 (não provado)
};

struct Range {
  uint32_t cur;
  uint32_t end;
  int32_t step;
  int type;
};

// Classificador 0x8006ECA0. `type` é o da faixa. Para um branch consulta o
// alvo; `target`/`entry` saem preenchidos na classe 13.
inline Class Classify(uint32_t insn, int type, uint32_t pc,
                      const UnwindMemory& mem, uint32_t* target,
                      PdataEntry* entry) {
  const uint32_t op = insn >> 26;
  const uint32_t rt = Rt(insn);
  const uint32_t ra = Ra(insn);
  const bool base_ok = type == 2 ? ra == 1 : (type == 3 && (ra == 1 || ra == 12));
  if (op == 18 && type == 2) {
    const bool lk = insn & 1;
    const bool aa = insn & 2;
    int32_t li = int32_t(insn & 0x03FFFFFC);
    if (li & 0x02000000) li |= ~0x03FFFFFF;
    const uint32_t tgt = (aa ? 0 : pc) + uint32_t(li);
    if (lk) {
      // Uma função comum, que começa em mflr, não é milicode.
      const uint32_t first = mem.read_insn(tgt);
      if ((first >> 26) == 31 && ((first >> 1) & 0x3FF) == 339 &&
          (first & 0x001FF800) == 0x00080000) {  // mfspr rT,LR
        return Class::kNone;
      }
    }
    PdataEntry e{};
    if (!mem.lookup_function || !mem.lookup_function(tgt, &e)) {
      return Class::kNone;
    }
    const uint32_t t = e.word1 >> 30;
    if (t == 0 && lk) {
      *target = tgt;
      *entry = e;
      return Class::kMilicode;
    }
    if (t == 2 && !lk) return Class::kBranchToRegion;
    return Class::kNone;
  }
  if ((insn & 0xFC1FFFFF) == 0x7C0802A6) {
    return type == 2 ? Class::kMflr : Class::kNone;
  }
  if ((insn & 0xFC1FFFFF) == 0x7C000026) {
    return (type == 2 || type == 3) ? Class::kMfcr : Class::kNone;
  }
  if (op == 62 && (insn & 3) == 0 && base_ok) return Class::kStd;
  if (op == 36 && base_ok) return Class::kStw;
  if (op == 54 && base_ok) return Class::kStfd;
  if ((insn & 0xFFFF0000) == 0x94210000) {
    if (type == 2 || type == 3) return Class::kStwuBack;
    if (type == 1) return Class::kStwuFront;
    return Class::kNone;
  }
  if (op == 31 && ((insn >> 1) & 0x3FF) == 444 && (insn & 1) == 0 &&
      rt == Rb(insn)) {  // mr rA,rS: or rA,rS,rS
    if (type == 2 || type == 3) return rt == 1 ? Class::kNone : Class::kMr;
    if (type == 1 && rt == 1 && ra == 12) return Class::kMrFront;
    return Class::kNone;
  }
  if (type == 1 && op == 14 && rt == 12 && ra == 1) return Class::kAddiFront;
  return Class::kNone;
}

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

  out.establisher_frame = uint32_t(ctx.gpr[1]);
  // 0x8006F0DC: `blr` no ControlPc devolve o LR sem o -4.
  if (mem.read_insn(control_pc) == 0x4E800020) {
    out.outputs_written = true;
    out.status = VirtualUnwindStatus::kOk;
    out.in_function = false;
    out.next_pc = ctx.lr;
    return out;
  }

  // 0x8006F104: `b` sem link para uma função de tipo 2, ou .pdata de tipo 2,
  // vai para a varredura para frente, que não foi lida.
  {
    uint32_t tgt = 0;
    PdataEntry te{};
    if (Classify(mem.read_insn(control_pc), 2, control_pc, mem, &tgt, &te) ==
            Class::kBranchToRegion ||
        (entry->word1 & 0xC0000000u) == 0x80000000u) {
      return out;
    }
  }

  const uint32_t begin = entry->begin;
  const uint32_t prolog_end = begin + 4 * (entry->word1 & 0xFF);
  Range first{};
  first.type = 2;
  first.step = -4;
  first.end = begin - 4;
  if (control_pc < begin || control_pc >= prolog_end) {
    out.in_function = true;
    first.cur = prolog_end - 4;
  } else {
    out.in_function = false;
    first.cur = control_pc - 4;
  }

  UnwindContext work = ctx;
  uint32_t establisher = out.establisher_frame;
  uint32_t next_pc = ctx.lr - 4;  // r21 inicial (0x8006F1E0)
  bool seen_mflr = false;
  bool seen_stwu = false;
  std::vector<Range> stack{first};

  for (uint32_t guard = 0; !stack.empty(); ++guard) {
    if (guard > 100000) return out;
    Range& r = stack.back();
    if (r.cur == r.end) {
      stack.pop_back();
      continue;
    }
    const uint32_t pc = r.cur;
    const uint32_t insn = mem.read_insn(pc);
    const uint32_t rt = Rt(insn);
    const uint32_t ra = Ra(insn);
    const uint32_t ea =
        uint32_t(int64_t(uint32_t(work.gpr[ra])) + Extsh(insn));
    uint32_t target = 0;
    PdataEntry te{};
    const Class cls = Classify(insn, r.type, pc, mem, &target, &te);

    switch (cls) {
      case Class::kMflr:
        work.lr = uint32_t(work.gpr[rt]);
        if (!seen_mflr) {
          next_pc = work.lr - 4;
          seen_mflr = true;
        } else {
          next_pc += 4;
        }
        break;
      case Class::kMfcr:
        work.cr = uint32_t(work.gpr[rt]);
        break;
      case Class::kStd:
        work.gpr[rt] = mem.read64(ea);
        break;
      case Class::kStw:
        work.gpr[rt] = mem.read32(ea);
        break;
      case Class::kStfd:
        work.fpr[rt] = mem.read64(ea);
        break;
      case Class::kStwuBack:
        work.gpr[1] = mem.read32(uint32_t(work.gpr[1]));
        if (!seen_stwu) {
          seen_stwu = true;
          establisher = uint32_t(work.gpr[1]);
        }
        break;
      case Class::kStwuFront:
        work.gpr[12] = mem.read32(uint32_t(work.gpr[1]));
        break;
      case Class::kMr:
        work.gpr[ra] = work.gpr[rt];
        break;
      case Class::kMrFront:
      case Class::kAddiFront:
      case Class::kBranchToRegion:
        return out;  // não provado
      case Class::kMilicode: {
        // 0x8006F37C: A = o thunk, de trás para frente (tipo 3); B = o trecho
        // antes do `bl` (tipo 1); a faixa atual recomeça em pc-4.
        const uint32_t len_words = (te.word1 >> 8) & 0x3FFFFF;
        const Range a{te.begin + 4 * len_words - 4, target - 4, -4, 3};
        const Range b{pc - 4, r.end, -4, 1};
        r.cur = pc - 4;
        stack.push_back(a);
        stack.push_back(b);
        continue;  // sem o passo de fim de instrução
      }
      case Class::kNone:
        break;
    }
    r.cur += uint32_t(r.step);
  }

  ctx = work;
  out.outputs_written = true;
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
