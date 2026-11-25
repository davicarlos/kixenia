/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/fpu_state_save.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("KeSaveFloatingPointState: zera FPSCR e f0", "[fpu]") {
  FpuSaveState state;
  double f[32] = {};
  f[0] = 7.0;
  f[1] = 1.5;
  uint32_t fpscr = 1;  // arredondar para zero
  FpuSave(state, f, fpscr);
  REQUIRE(f[0] == 0.0);
  REQUIRE(f[1] == 1.5);
  REQUIRE(fpscr == 0);
  REQUIRE(state.in_region);
}

TEST_CASE("KeRestoreFloatingPointState: devolve FPRs e FPSCR do 1º Save",
          "[fpu]") {
  FpuSaveState state;
  double f[32] = {};
  f[0] = 7.0;
  f[1] = 1.5;
  uint32_t fpscr = 1;
  FpuSave(state, f, fpscr);
  f[1] = 9.0;
  fpscr = 3;
  FpuSave(state, f, fpscr);  // aninhado: não regrava o estado da thread
  FpuRestore(state, f, fpscr);
  REQUIRE(f[0] == 7.0);
  REQUIRE(f[1] == 1.5);
  REQUIRE(fpscr == 1);
  REQUIRE_FALSE(state.in_region);
}

TEST_CASE("KeRestoreFloatingPointState: sem Save recarrega o salvo",
          "[fpu]") {
  FpuSaveState state;
  state.saved_f[2] = 4.25;
  state.saved_fpscr = 2;
  double f[32] = {};
  f[2] = 1.0;
  uint32_t fpscr = 0;
  FpuRestore(state, f, fpscr);
  REQUIRE(f[2] == 4.25);
  REQUIRE(fpscr == 2);
}

}  // namespace
