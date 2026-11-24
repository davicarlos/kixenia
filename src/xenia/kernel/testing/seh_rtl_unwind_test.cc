/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <vector>

#include "xenia/kernel/util/seh_rtl_unwind.h"

namespace {

using namespace xe::kernel::util;
using namespace xe::kernel::util::seh;

constexpr uint32_t kLow = 0x70000000;
constexpr uint32_t kHigh = 0x70010000;
constexpr uint32_t kF1 = 0x7000FF00;  // com handler
constexpr uint32_t kF2 = 0x7000FFA0;  // sem handler

struct Scene {
  std::vector<uint32_t> raised;
  std::vector<uint32_t> handler_flags;
  std::vector<uint32_t> handler_frames;
  int32_t disposition = 1;
  uint32_t extra_frame_after_f2 = kHigh;
  RtlUnwindEnv Env() {
    RtlUnwindEnv e;
    e.stack_low = kLow;
    e.stack_high = kHigh;
    // pc 0x1000 -> frame F1 (com handler), 0x2000 -> F2, 0x3000 -> topo.
    e.lookup = [](uint32_t pc, FoundFunction* out) {
      if (pc == 0x1000) {
        *out = {{0x1000, 0xC0000010}, 0x9000};
        return true;
      }
      if (pc == 0x2000) {
        *out = {{0x2000, 0x00000010}, 0x9008};
        return true;
      }
      return false;
    };
    e.virtual_unwind = [this](uint32_t pc, const FoundFunction* f,
                              UnwindContext& ctx, uint32_t* next,
                              bool* in_fn, uint32_t* frame, bool* wrote) {
      if (!f) {
        *next = pc + 4;
        *frame = kHigh;
        *wrote = true;
        return true;
      }
      *in_fn = true;
      *wrote = true;
      if (pc == 0x1000) {
        *frame = kF1;
        *next = 0x2000;
      } else {
        *frame = extra_frame_after_f2 == kHigh ? kF2 : extra_frame_after_f2;
        *next = 0x3000;
      }
      ctx.gpr[1] = *frame;
      return true;
    };
    e.call_handler = [this](const ExceptionRecord& er, uint32_t frame,
                            UnwindContext&, const DispatcherContext&) {
      handler_flags.push_back(er.flags);
      handler_frames.push_back(frame);
      return disposition;
    };
    e.raise_status = [this](uint32_t s) { raised.push_back(s); };
    return e;
  }
};

TEST_CASE("RtlUnwind: handler recebe UNWINDING sem EXIT_UNWIND", "[seh]") {
  Scene sc;
  UnwindContext ctx{};
  ctx.gpr[1] = kLow + 0x100;
  auto out = RtlUnwindCore(0, 0x82001000, nullptr, 7, ctx, 0x1000, sc.Env());
  REQUIRE(sc.handler_flags.size() == 1);
  REQUIRE(sc.handler_flags[0] == 2);  // não 6
  REQUIRE(sc.handler_frames[0] == kF1);
  REQUIRE(out.er.code == kStatusUnwindRecordMissing);
  REQUIRE(out.er.address == 0x1000);
  // O handler regrava as flags do registro (2), apagando o EXIT_UNWIND.
  REQUIRE(out.er.flags == 2);
}

TEST_CASE("RtlUnwind: sem nenhum handler o registro guarda EXIT_UNWIND",
          "[seh]") {
  Scene sc;
  UnwindContext ctx{};
  ctx.gpr[1] = kLow + 0x100;
  auto out = RtlUnwindCore(0, 0x82001000, nullptr, 7, ctx, 0x2000, sc.Env());
  REQUIRE(sc.handler_flags.empty());
  REQUIRE(out.er.flags == 4);
  REQUIRE(out.action == RtlUnwindAction::kRaiseUnhandled);
}

TEST_CASE("RtlUnwind: frame alvo soma TARGET_UNWIND e restaura o contexto",
          "[seh]") {
  Scene sc;
  UnwindContext ctx{};
  ctx.gpr[1] = kLow + 0x100;
  auto out = RtlUnwindCore(kF1, 0x82001000, nullptr, 7, ctx, 0x1000, sc.Env());
  REQUIRE(sc.handler_flags.size() == 1);
  REQUIRE(sc.handler_flags[0] == 0x22);
  REQUIRE(out.action == RtlUnwindAction::kContinueAtTarget);
  REQUIRE(out.ctx.gpr[3] == 7);
  REQUIRE(out.ctx.iar == 0x82001000);
}

TEST_CASE("RtlUnwind: sem alvo (0) e sem parar, termina em NtRaiseException",
          "[seh]") {
  Scene sc;
  UnwindContext ctx{};
  ctx.gpr[1] = kLow + 0x100;
  auto out = RtlUnwindCore(0, 0x82001000, nullptr, 7, ctx, 0x1000, sc.Env());
  REQUIRE(out.action == RtlUnwindAction::kRaiseUnhandled);
}

TEST_CASE("RtlUnwind: frame inválido levanta 0xC0000028", "[seh]") {
  Scene sc;
  sc.extra_frame_after_f2 = kHigh + 8;  // acima do topo
  UnwindContext ctx{};
  ctx.gpr[1] = kLow + 0x100;
  auto out = RtlUnwindCore(0, 0x82001000, nullptr, 7, ctx, 0x2000, sc.Env());
  REQUIRE(sc.raised.size() >= 1);
  REQUIRE(sc.raised[0] == kStatusBadUnwindFrame);
  (void)out;
}

TEST_CASE("RtlUnwind: disposição inesperada levanta 0xC0000026", "[seh]") {
  Scene sc;
  sc.disposition = 0;
  UnwindContext ctx{};
  ctx.gpr[1] = kLow + 0x100;
  RtlUnwindCore(0, 0x82001000, nullptr, 7, ctx, 0x1000, sc.Env());
  REQUIRE(!sc.raised.empty());
  REQUIRE(sc.raised[0] == kStatusBadDisposition);
}

TEST_CASE("RtlUnwind: um ExceptionRecord dado é usado como está", "[seh]") {
  Scene sc;
  ExceptionRecord er;
  er.code = 0xC0000005;
  er.address = 0x1234;
  UnwindContext ctx{};
  ctx.gpr[1] = kLow + 0x100;
  auto out = RtlUnwindCore(kF1, 0x82001000, &er, 0, ctx, 0x1000, sc.Env());
  REQUIRE(out.er.code == 0xC0000005);
  REQUIRE(out.er.address == 0x1234);
}

}  // namespace
