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

#include "xenia/kernel/util/seh_dispatch_exception.h"

namespace {

using namespace xe::kernel::util;
using namespace xe::kernel::util::seh;

constexpr uint32_t kLow = 0x70000000;
constexpr uint32_t kHigh = 0x70010000;

struct Scene {
  std::vector<int32_t> dispositions;  // por chamada do handler
  size_t calls = 0;
  std::vector<uint32_t> raised;
  uint32_t frame1 = 0x7000FF00;
  uint32_t frame2 = 0x7000FFA0;
  bool handler_in_f2 = false;
  bool modify_ctx = false;
  DispatchExceptionEnv Env() {
    DispatchExceptionEnv e;
    e.stack_low = kLow;
    e.stack_high = kHigh;
    e.lookup = [this](uint32_t pc, FoundFunction* out) {
      if (pc == 0x1000) {
        *out = {{0x1000, 0xC0000010}, 0x9000};
        return true;
      }
      if (pc == 0x2000) {
        *out = {{0x2000, handler_in_f2 ? 0xC0000010u : 0x10u}, 0x9008};
        return true;
      }
      return false;
    };
    e.virtual_unwind = [this](uint32_t pc, const FoundFunction* f,
                              UnwindContext& c, uint32_t* next, bool* in_fn,
                              uint32_t* frame, bool* wrote) {
      *wrote = true;
      if (!f) {
        *next = pc;  // sem entrada e sem progresso
        return true;
      }
      *in_fn = true;
      if (pc == 0x1000) {
        *frame = frame1;
        *next = 0x2000;
      } else {
        *frame = frame2;
        *next = 0x3000;
      }
      c.gpr[1] = *frame;
      return true;
    };
    e.call_handler = [this](ExceptionRecord&, uint32_t, UnwindContext& c,
                            DispatcherContext&) {
      const int32_t d = calls < dispositions.size() ? dispositions[calls] : 1;
      ++calls;
      if (modify_ctx) c.gpr[3] = 0x1234;
      return d;
    };
    e.raise_status = [this](uint32_t s) { raised.push_back(s); };
    return e;
  }
};

UnwindContext Ctx() {
  UnwindContext c{};
  c.iar = 0x1000;
  c.gpr[1] = kLow + 0x100;
  return c;
}

TEST_CASE("DispatchException: handler que devolve ContinueExecution trata e "
          "o contexto que ele alterou vale",
          "[seh]") {
  Scene sc;
  sc.dispositions = {0};
  sc.modify_ctx = true;
  ExceptionRecord er{0xC0000005, 0, 0};
  auto ctx = Ctx();
  auto r = DispatchException(er, ctx, sc.Env());
  REQUIRE(r == DispatchExceptionResult::kHandled);
  REQUIRE(ctx.gpr[3] == 0x1234);
}

TEST_CASE("DispatchException: ContinueSearch segue ao frame seguinte; sem "
          "handler algum fica sem tratar",
          "[seh]") {
  Scene sc;
  sc.dispositions = {1, 1};
  sc.handler_in_f2 = true;
  ExceptionRecord er{0xC0000005, 0, 0};
  auto ctx = Ctx();
  auto r = DispatchException(er, ctx, sc.Env());
  REQUIRE(sc.calls == 2);
  REQUIRE(r == DispatchExceptionResult::kUnhandled);
}

TEST_CASE("DispatchException: disposição inválida levanta 0xC0000026",
          "[seh]") {
  Scene sc;
  sc.dispositions = {5};
  ExceptionRecord er{0xC0000005, 0, 0};
  auto ctx = Ctx();
  auto r = DispatchException(er, ctx, sc.Env());
  REQUIRE(sc.raised.size() == 1);
  REQUIRE(sc.raised[0] == kStatusBadDisposition);
  REQUIRE(r == DispatchExceptionResult::kUnhandled);
}

TEST_CASE("DispatchException: ContinueExecution em exceção não continuável "
          "levanta 0xC0000025 e segue",
          "[seh]") {
  Scene sc;
  sc.dispositions = {0};
  ExceptionRecord er{0xC0000005, 1, 0};
  auto ctx = Ctx();
  auto r = DispatchException(er, ctx, sc.Env());
  REQUIRE(sc.raised.size() == 1);
  REQUIRE(sc.raised[0] == kStatusNoncontinuable);
  REQUIRE(r == DispatchExceptionResult::kUnhandled);
}

TEST_CASE("DispatchException: frame fora da pilha marca STACK_INVALID e não "
          "trata",
          "[seh]") {
  Scene sc;
  sc.frame1 = kHigh + 0x100;
  ExceptionRecord er{0xC0000005, 0, 0};
  auto ctx = Ctx();
  auto r = DispatchException(er, ctx, sc.Env());
  REQUIRE(r == DispatchExceptionResult::kUnhandled);
  REQUIRE((er.flags & kExceptionStackInvalid) != 0);
  REQUIRE(sc.calls == 0);
}

TEST_CASE("DispatchException: frame desalinhado também é inválido", "[seh]") {
  Scene sc;
  sc.frame1 = 0x7000FF04;
  ExceptionRecord er{0xC0000005, 0, 0};
  auto ctx = Ctx();
  DispatchException(er, ctx, sc.Env());
  REQUIRE((er.flags & kExceptionStackInvalid) != 0);
}

TEST_CASE("DispatchException: sem função alguma não há handler", "[seh]") {
  Scene sc;
  ExceptionRecord er{0xC0000005, 0, 0};
  auto ctx = Ctx();
  ctx.iar = 0x5000;
  auto r = DispatchException(er, ctx, sc.Env());
  REQUIRE(r == DispatchExceptionResult::kUnhandled);
  REQUIRE(sc.calls == 0);
}

}  // namespace
