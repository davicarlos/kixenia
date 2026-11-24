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

TEST_CASE("VirtualUnwind: o que não está provado é recusado sem alterar o "
          "CONTEXT",
          "[seh]") {
  Fake f;
  BuildPrologue(f, 0x6FFFFFA0, 0x70000000, 0x82004444);
  UnwindContext ctx{};
  ctx.gpr[1] = 0x6FFFFFA0;
  auto e = Entry();
  // bl no prólogo (thunk de milicode, classe 13).
  f.insns[kBegin + 4] = 0x48000F01;
  auto r = VirtualUnwind(kBegin + 16, &e, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kUnsupported);
  REQUIRE(ctx.gpr[1] == 0x6FFFFFA0);
  // Tipo de .pdata diferente de 0.
  f.insns[kBegin + 4] = kStwR12;
  PdataEntry e2{kBegin, (2u << 30) | (16u << 8) | 3};
  r = VirtualUnwind(kBegin + 16, &e2, ctx, f.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kUnsupported);
  // Sem mflr: o NextPc não é conhecido.
  Fake g;
  g.insns[kBegin] = 0x60000000;
  g.insns[kBegin + 4] = 0x60000000;
  g.insns[kBegin + 8] = 0x60000000;
  r = VirtualUnwind(kBegin + 16, &e, ctx, g.Mem());
  REQUIRE(r.status == VirtualUnwindStatus::kUnsupported);
}

}  // namespace
