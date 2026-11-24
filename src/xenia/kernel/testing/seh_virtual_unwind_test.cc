/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <cstring>
#include <map>

#include "xenia/kernel/util/seh_virtual_unwind.h"

namespace {

using namespace xe::kernel::util;
using namespace xe::kernel::util::seh;

constexpr uint32_t kBegin = 0x82001000;
constexpr uint32_t kMflrR12 = 0x7D8802A6;
constexpr uint32_t kStwR12 = 0x9181FFF8;   // stw r12,-8(r1)
constexpr uint32_t kStwuR1 = 0x9421FFA0;   // stwu r1,-0x60(r1)
constexpr uint32_t kBlr = 0x4E800020;

struct Fake {
  std::map<uint32_t, uint32_t> insns;
  std::map<uint32_t, uint64_t> words;
  UnwindMemory Mem() {
    UnwindMemory m;
    m.read_insn = [this](uint32_t pc) { return insns[pc]; };
    m.read32 = [this](uint32_t a) { return uint32_t(words[a]); };
    m.read64 = [this](uint32_t a) { return words[a]; };
    return m;
  }
};

// word1: prólogo de 3 palavras, função de 16 palavras.
PdataEntry Entry(uint32_t prolog = 3) { return {kBegin, (16u << 8) | prolog}; }

// Prólogo: mflr r12; stw r12,-8(r1); stwu r1,-0x60(r1). O frame novo guarda o
// back chain (SP antigo) na sua primeira palavra e o LR em SP antigo - 8.
void BuildPrologue(Fake& f, uint32_t sp_new, uint32_t sp_old,
                   uint32_t saved_lr) {
  f.insns[kBegin] = kMflrR12;
  f.insns[kBegin + 4] = kStwR12;
  f.insns[kBegin + 8] = kStwuR1;
  f.words[sp_new] = sp_old;
  f.words[sp_old - 8] = saved_lr;
}

TEST_CASE("VirtualUnwind: sem entrada devolve LR-4 sem tocar em nada",
          "[seh]") {
  Fake f;
  UnwindContext ctx{};
  ctx.lr = 0x82005000;
  auto r = VirtualUnwind(kBegin, nullptr, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kOk);
  REQUIRE(r.next_pc == 0x82004FFC);
  REQUIRE_FALSE(r.outputs_written);
}

TEST_CASE("VirtualUnwind: blr devolve o LR sem o -4", "[seh]") {
  Fake f;
  f.insns[kBegin + 20] = kBlr;
  UnwindContext ctx{};
  ctx.lr = 0x82005000;
  ctx.gpr[1] = 0x70000000;
  auto e = Entry();
  auto r = VirtualUnwind(kBegin + 20, &e, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kOk);
  REQUIRE(r.next_pc == 0x82005000);
  REQUIRE(r.outputs_written);
  REQUIRE_FALSE(r.in_function);
  REQUIRE(r.establisher_frame == 0x70000000);
}

TEST_CASE("VirtualUnwind: prólogo completo restaura r1, LR e o NextPc",
          "[seh]") {
  Fake f;
  const uint32_t sp_new = 0x6FFFFFA0, sp_old = 0x70000000;
  BuildPrologue(f, sp_new, sp_old, 0x82004444);
  UnwindContext ctx{};
  ctx.gpr[1] = sp_new;
  ctx.lr = 0x82009999;  // LR atual (lixo), é restaurado pelo mflr
  ctx.gpr[12] = 0;
  auto e = Entry();
  auto r = VirtualUnwind(kBegin + 16, &e, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kOk);
  REQUIRE(r.in_function);
  REQUIRE(ctx.gpr[1] == sp_old);
  REQUIRE(ctx.lr == 0x82004444);
  REQUIRE(r.next_pc == 0x82004440);
  REQUIRE(r.establisher_frame == sp_old);
}

TEST_CASE("VirtualUnwind: PC dentro do prólogo só desfaz o que já rodou",
          "[seh]") {
  Fake f;
  const uint32_t sp_old = 0x70000000;
  BuildPrologue(f, 0x6FFFFFA0, sp_old, 0x82004444);
  UnwindContext ctx{};
  ctx.gpr[1] = sp_old;  // o stwu ainda não rodou
  auto e = Entry();
  auto r = VirtualUnwind(kBegin + 8, &e, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kOk);
  REQUIRE_FALSE(r.in_function);
  REQUIRE(r.next_pc == 0x82004440);
  REQUIRE(ctx.gpr[1] == sp_old);
  REQUIRE(ctx.lr == 0x82004444);
}

TEST_CASE("VirtualUnwind: bl para função comum ou sem entrada é ignorado",
          "[seh]") {
  Fake f;
  const uint32_t sp_new = 0x6FFFFFA0, sp_old = 0x70000000;
  BuildPrologue(f, sp_new, sp_old, 0x82004444);
  f.insns[kBegin + 4] = kStwR12;
  UnwindContext ctx{};
  ctx.gpr[1] = sp_new;
  auto e = Entry();
  auto r = VirtualUnwind(kBegin + 16, &e, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kOk);
  // Sem mflr no prólogo o NextPc é LR-4 (r21 inicial).
  Fake g;
  g.insns[kBegin] = 0x60000000;
  g.insns[kBegin + 4] = 0x60000000;
  g.insns[kBegin + 8] = 0x60000000;
  UnwindContext c2{};
  c2.lr = 0x82007000;
  r = VirtualUnwind(kBegin + 16, &e, c2, g.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kOk);
  REQUIRE(r.next_pc == 0x82006FFC);
}

TEST_CASE("VirtualUnwind: .pdata de tipo 2 (varredura para frente) é recusado",
          "[seh]") {
  Fake f;
  BuildPrologue(f, 0x6FFFFFA0, 0x70000000, 0x82004444);
  UnwindContext ctx{};
  ctx.gpr[1] = 0x6FFFFFA0;
  PdataEntry e2{kBegin, (2u << 30) | (16u << 8) | 3};
  auto r = VirtualUnwind(kBegin + 16, &e2, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kUnsupported);
  REQUIRE(ctx.gpr[1] == 0x6FFFFFA0);
}

// Vetor do kernel 1888: __savegprlr_14 em 0x800BCAB0 e uma função que o chama.
TEST_CASE("VirtualUnwind: classe 13, prólogo com bl __savegprlr", "[seh]") {
  constexpr uint32_t kThunk = 0x800BCAB0;
  constexpr uint32_t kFn = 0x80072FF8;
  const uint32_t thunk_words[] = {
      0xf9c1ff68, 0xf9e1ff70, 0xfa01ff78, 0xfa21ff80, 0xfa41ff88, 0xfa61ff90,
      0xfa81ff98, 0xfaa1ffa0, 0xfac1ffa8, 0xfae1ffb0, 0xfb01ffb8, 0xfb21ffc0,
      0xfb41ffc8, 0xfb61ffd0, 0xfb81ffd8, 0xfba1ffe0, 0xfbc1ffe8, 0xfbe1fff0,
      0x9181fff8, 0x4e800020};
  Fake f;
  for (int i = 0; i < 20; ++i) f.insns[kThunk + 4 * i] = thunk_words[i];
  f.insns[kFn] = 0x7d8802a6;      // mflr r12
  f.insns[kFn + 4] = 0x48049ab5;  // bl 0x800BCAB0
  f.insns[kFn + 8] = 0x9421fe60;  // stwu r1,-416(r1)
  const uint32_t sp_new = 0x70010000, sp_old = 0x700101A0;
  f.words[sp_new] = sp_old;
  f.words[sp_old - 8] = 0x82001234;
  for (int k = 0; k < 18; ++k) f.words[0x70010108 + 8 * k] = 0xA0 + k;

  PdataEntry fn{kFn, 0x4000C603};
  PdataEntry thunk{kThunk, 0x1414};
  UnwindMemory m = f.Mem();
  m.lookup_function = [&](uint32_t pc, PdataEntry* out) {
    if (pc == kThunk) {
      *out = thunk;
      return true;
    }
    return false;
  };
  UnwindContext ctx{};
  ctx.gpr[1] = sp_new;
  ctx.lr = 0xDEAD0000;
  ctx.cr = 0xBAD;
  auto r = VirtualUnwind(0x80073004, &fn, ctx, m);
  REQUIRE(r.status == VirtualUnwindStatus::kOk);
  REQUIRE(r.in_function);
  REQUIRE(r.next_pc == 0x82001230);
  REQUIRE(r.establisher_frame == sp_old);
  REQUIRE(ctx.gpr[1] == sp_old);
  REQUIRE(ctx.gpr[12] == 0x82001234);
  REQUIRE(ctx.lr == 0x82001234);
  for (int k = 0; k < 18; ++k) REQUIRE(ctx.gpr[14 + k] == 0xA0u + k);
}

TEST_CASE("VirtualUnwind: bl para função que não é milicode não empilha nada",
          "[seh]") {
  Fake f;
  BuildPrologue(f, 0x6FFFFFA0, 0x70000000, 0x82004444);
  f.insns[kBegin + 4] = 0x48049ab5;  // bl, mas lookup_function não acha nada
  UnwindContext ctx{};
  ctx.gpr[1] = 0x6FFFFFA0;
  auto e = Entry();
  auto r = VirtualUnwind(kBegin + 16, &e, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kOk);
}

}  // namespace
