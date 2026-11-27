/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/message_box_args.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XamShowMessageBoxUI: chamadas comuns passam", "[msgbox]") {
  REQUIRE(MessageBoxArgsValid(0, 1, 0, 0, true));
  REQUIRE(MessageBoxArgsValid(0xFF, 3, 2, 2, true));  // icone de alerta
  REQUIRE(MessageBoxArgsValid(3, 2, 1, 0x2000, true));
  // Sem botoes num dos modos 0x370000 (senha).
  REQUIRE(MessageBoxArgsValid(0, 0, 0, 0x00010000, true));
}

TEST_CASE("XamShowMessageBoxUI: 87 como no 17559", "[msgbox]") {
  REQUIRE_FALSE(MessageBoxArgsValid(4, 1, 0, 0, true));
  REQUIRE_FALSE(MessageBoxArgsValid(0, 1, 0, 0x8, true));
  REQUIRE_FALSE(MessageBoxArgsValid(0, 4, 0, 0, true));
  REQUIRE_FALSE(MessageBoxArgsValid(0, 2, 2, 0, true));
  REQUIRE_FALSE(MessageBoxArgsValid(0, 0, 0, 0, true));
  REQUIRE_FALSE(MessageBoxArgsValid(0, 1, 0, 0, false));
  REQUIRE_FALSE(MessageBoxArgsValid(0, 2, 0, 0x300000, true));
  REQUIRE(MessageBoxArgsValid(0, 1, 0, 0x100000, true));
  REQUIRE_FALSE(MessageBoxArgsValid(0, 2, 1, 0x100000, true));
  REQUIRE(MessageBoxArgsValid(0, 2, 1, 0x200000, true));
  REQUIRE_FALSE(MessageBoxArgsValid(0, 2, 0, 0x200000, true));
}

}  // namespace
