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

TEST_CASE("SEH dispatch: filtro positivo desenrola até o JumpTarget",
          "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0x1200}};
  DispatchCallbacks cb;
  cb.run_filter = [](const ScopeEntry&) { return 1; };
  cb.run_finalizer = [](const ScopeEntry&, uint32_t) { FAIL(); };
  auto r = DispatchScopes(scopes, 0x1050, 0, 0, cb);
  REQUIRE(r.unwind_to_target);
  REQUIRE(r.jump_target == 0x1200);
}

TEST_CASE("SEH dispatch: filtro negativo continua a execução", "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0x1200}};
  DispatchCallbacks cb;
  cb.run_filter = [](const ScopeEntry&) { return -1; };
  cb.run_finalizer = [](const ScopeEntry&, uint32_t) { FAIL(); };
  auto r = DispatchScopes(scopes, 0x1050, 0, 0, cb);
  REQUIRE(r.disposition == Disposition::kContinueExecution);
  REQUIRE_FALSE(r.unwind_to_target);
}

TEST_CASE("SEH dispatch: filtro zero segue ao próximo escopo; __finally é "
          "ignorado na primeira fase",
          "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0},
                                    {0x1000, 0x1100, 0x2010, 0x1300},
                                    {0x1000, 0x1100, 0x2020, 0x1400}};
  int calls = 0;
  DispatchCallbacks cb;
  cb.run_filter = [&](const ScopeEntry& e) {
    ++calls;
    return e.jump_target == 0x1300 ? 0 : 1;
  };
  cb.run_finalizer = [](const ScopeEntry&, uint32_t) { FAIL(); };
  auto r = DispatchScopes(scopes, 0x1050, 0, 0, cb);
  REQUIRE(calls == 2);
  REQUIRE(r.unwind_to_target);
  REQUIRE(r.jump_target == 0x1400);
}

TEST_CASE("SEH dispatch: sem escopo aplicável continua a busca", "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0x1200}};
  DispatchCallbacks cb;
  cb.run_filter = [](const ScopeEntry&) { return 1; };
  cb.run_finalizer = [](const ScopeEntry&, uint32_t) {};
  auto r = DispatchScopes(scopes, 0x5000, 0, 0, cb);
  REQUIRE(r.disposition == Disposition::kContinueSearch);
  REQUIRE_FALSE(r.unwind_to_target);
}

TEST_CASE("SEH dispatch: desenrolar roda o finalizador com End+4", "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0}};
  uint32_t seen_pc = 0;
  int finals = 0;
  DispatchCallbacks cb;
  cb.run_filter = [](const ScopeEntry&) { return 1; };
  cb.run_finalizer = [&](const ScopeEntry&, uint32_t pc) {
    seen_pc = pc;
    ++finals;
  };
  auto r = DispatchScopes(scopes, 0x1050, kFlagUnwinding, 0x9000, cb);
  REQUIRE(finals == 1);
  REQUIRE(seen_pc == 0x1104);
  REQUIRE(r.disposition == Disposition::kContinueSearch);
}

TEST_CASE("SEH dispatch: desenrolar para no escopo do alvo", "[seh]") {
  std::vector<ScopeEntry> scopes = {{0x1000, 0x1100, 0x2000, 0}};
  DispatchCallbacks cb;
  cb.run_filter = [](const ScopeEntry&) { return 1; };
  cb.run_finalizer = [](const ScopeEntry&, uint32_t) { FAIL(); };
  auto r = DispatchScopes(scopes, 0x1050, kFlagUnwinding, 0x1080, cb);
  REQUIRE(r.disposition == Disposition::kContinueSearch);
}

}  // namespace
