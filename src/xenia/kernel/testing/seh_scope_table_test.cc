/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/seh_scope_table.h"

namespace {

using namespace xe::kernel::util::seh;

TEST_CASE("SEH: flags de desenrolar (0x66)", "[seh]") {
  REQUIRE_FALSE(IsUnwinding(0));
  REQUIRE_FALSE(IsUnwinding(1));  // EXCEPTION_NONCONTINUABLE
  REQUIRE(IsUnwinding(kFlagUnwinding));
  REQUIRE(IsUnwinding(kFlagExitUnwind));
  REQUIRE(IsUnwinding(kFlagTargetUnwind));
  REQUIRE(IsUnwinding(kFlagCollided));
}

TEST_CASE("SEH: primeira fase só considera __except no intervalo", "[seh]") {
  const ScopeEntry except{0x1000, 0x1100, 0x2000, 0x3000};
  const ScopeEntry fin{0x1000, 0x1100, 0x2000, 0};
  REQUIRE(ScopeHandlesDispatch(except, 0x1000));
  REQUIRE(ScopeHandlesDispatch(except, 0x10FC));
  REQUIRE_FALSE(ScopeHandlesDispatch(except, 0x1100));  // End é exclusivo
  REQUIRE_FALSE(ScopeHandlesDispatch(except, 0x0FFC));
  REQUIRE_FALSE(ScopeHandlesDispatch(fin, 0x1010));  // __finally ignorado
}

TEST_CASE("SEH: resultado do filtro", "[seh]") {
  REQUIRE(ClassifyFilterResult(-1) == FilterAction::kContinueExecution);
  REQUIRE(ClassifyFilterResult(0) == FilterAction::kNextScope);
  REQUIRE(ClassifyFilterResult(1) == FilterAction::kUnwindToTarget);
}

TEST_CASE("SEH: desenrolar roda o finally e para no alvo", "[seh]") {
  const ScopeEntry fin{0x1000, 0x1100, 0x2000, 0};
  const ScopeEntry except{0x1000, 0x1100, 0x2000, 0x3000};

  // pc fora do escopo: nada a fazer.
  REQUIRE(PlanUnwindStep(fin, 0x2000, 0x9000).action == UnwindAction::kSkip);

  // finally com alvo fora do escopo: roda e o ControlPc vira End + 4.
  auto t = PlanUnwindStep(fin, 0x1010, 0x9000);
  REQUIRE(t.action == UnwindAction::kTerminate);
  REQUIRE(t.new_control_pc == 0x1104);

  // alvo dentro do escopo (End inclusivo): para sem rodar.
  REQUIRE(PlanUnwindStep(fin, 0x1010, 0x1100).action == UnwindAction::kStop);
  REQUIRE(PlanUnwindStep(fin, 0x1010, 0x1104).action ==
          UnwindAction::kTerminate);

  // __except: para quando o alvo é o JumpTarget, senão ignora.
  REQUIRE(PlanUnwindStep(except, 0x1010, 0x3000).action ==
          UnwindAction::kStop);
  REQUIRE(PlanUnwindStep(except, 0x1010, 0x9000).action ==
          UnwindAction::kSkip);
}

}  // namespace
