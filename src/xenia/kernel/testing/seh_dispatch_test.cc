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

#include "xenia/kernel/util/seh_dispatch.h"

namespace {

using namespace xe::kernel::util::seh;

DispatchCallbacks Make(int32_t filter, int* filters, int* finals,
                       int* unwinds, bool jumps = false,
                       uint32_t* jump_to = nullptr) {
  DispatchCallbacks cb;
  cb.run_filter = [=](const ScopeEntry&) {
    if (filters) ++*filters;
    return filter;
  };
  cb.run_finalizer = [=](const ScopeEntry&) {
    if (finals) ++*finals;
  };
  cb.unwind_to = [=](const ScopeEntry& e) {
    if (unwinds) ++*unwinds;
    if (jump_to) *jump_to = e.jump_target;
    return jumps;
  };
  return cb;
}

TEST_CASE("SEH dispatch: filtro negativo retorna ContinueExecution sem "
          "desenrolar",
          "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0x1200}};
  int unwinds = 0;
  auto r = DispatchScopes(scopes, 0x1050, 0, 0,
                          Make(-1, nullptr, nullptr, &unwinds));
  REQUIRE(r.disposition == Disposition::kContinueExecution);
  REQUIRE(unwinds == 0);
}

TEST_CASE("SEH dispatch: filtro positivo chama o RtlUnwind e, se ele "
          "voltar, o laço continua e devolve 1",
          "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0x1200},
                                    {0x1000, 0x1100, 0x2010, 0x1300}};
  int filters = 0, unwinds = 0;
  uint32_t jump = 0;
  auto r = DispatchScopes(scopes, 0x1050, 0, 0,
                          Make(1, &filters, nullptr, &unwinds, false, &jump));
  REQUIRE(filters == 2);  // o laço continuou
  REQUIRE(unwinds == 2);
  REQUIRE(jump == 0x1300);
  REQUIRE(r.disposition == Disposition::kContinueSearch);
}

TEST_CASE("SEH dispatch: se o desenrolar saltou, o laço termina", "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0x1200},
                                    {0x1000, 0x1100, 0x2010, 0x1300}};
  int filters = 0, unwinds = 0;
  DispatchScopes(scopes, 0x1050, 0, 0,
                 Make(1, &filters, nullptr, &unwinds, true));
  REQUIRE(filters == 1);
  REQUIRE(unwinds == 1);
}

TEST_CASE("SEH dispatch: filtro zero segue ao próximo escopo; __finally é "
          "ignorado no despacho",
          "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0},
                                    {0x1000, 0x1100, 0x2010, 0x1300}};
  int filters = 0, finals = 0;
  auto r = DispatchScopes(scopes, 0x1050, 0, 0,
                          Make(0, &filters, &finals, nullptr));
  REQUIRE(filters == 1);
  REQUIRE(finals == 0);
  REQUIRE(r.disposition == Disposition::kContinueSearch);
}

TEST_CASE("SEH dispatch: no desenrolar o ControlPc comparado é sempre o "
          "original (vetor do kernel)",
          "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0},
                                    {0x1000, 0x1100, 0x2010, 0}};
  int finals = 0;
  auto r = DispatchScopes(scopes, 0x1050, kFlagUnwinding, 0x2000,
                          Make(1, nullptr, &finals, nullptr));
  REQUIRE(finals == 2);  // o escopo B não é pulado por causa do End+4
  REQUIRE(r.control_pc_changed);
  REQUIRE(r.new_control_pc == 0x1104);
  REQUIRE(r.disposition == Disposition::kContinueSearch);
}

TEST_CASE("SEH dispatch: desenrolar para no escopo do alvo", "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0}};
  int finals = 0;
  auto r = DispatchScopes(scopes, 0x1050, kFlagUnwinding, 0x1080,
                          Make(1, nullptr, &finals, nullptr));
  REQUIRE(finals == 0);
  REQUIRE_FALSE(r.control_pc_changed);
}

TEST_CASE("SEH dispatch: __except no desenrolar para quando o alvo é o "
          "JumpTarget",
          "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0x1200}};
  int finals = 0;
  DispatchScopes(scopes, 0x1050, kFlagUnwinding, 0x1200,
                 Make(1, nullptr, &finals, nullptr));
  REQUIRE(finals == 0);
}

}  // namespace
