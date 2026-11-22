/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/last_action_press.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XCustomGetLastActionPressEx: sem dados devolve 232", "[xam]") {
  LastActionPress state;
  auto r = TakeLastActionPress(state, true, 1024);
  REQUIRE(r.status == kActionNoData);
  REQUIRE(r.consumed);
  REQUIRE(r.c == 0);
  REQUIRE(r.len == 0);
}

TEST_CASE("XCustomGetLastActionPressEx: entrega e zera", "[xam]") {
  LastActionPress state;
  state.a = 7;
  state.b = 9;
  state.c = 0x1122334455667788ull;
  state.len = 3;
  state.data = {1, 2, 3};
  auto r = TakeLastActionPress(state, true, 16);
  REQUIRE(r.status == kActionOk);
  REQUIRE(r.a == 7);
  REQUIRE(r.b == 9);
  REQUIRE(r.c == 0x1122334455667788ull);
  REQUIRE(r.len == 3);
  REQUIRE(r.data == std::vector<uint8_t>{1, 2, 3});
  // Segunda leitura: já foi consumido.
  REQUIRE(TakeLastActionPress(state, true, 16).status == kActionNoData);
}

TEST_CASE("XCustomGetLastActionPressEx: buffer pequeno não consome", "[xam]") {
  LastActionPress state;
  state.c = 5;
  state.len = 8;
  state.data.assign(8, 0xAB);
  auto r = TakeLastActionPress(state, true, 4);
  REQUIRE(r.status == kActionInsufficientBuffer);
  REQUIRE_FALSE(r.consumed);
  REQUIRE(r.len == 8);  // informa o tamanho necessário
  REQUIRE(state.c == 5);
  // Sem ponteiro de tamanho não há essa checagem.
  REQUIRE(TakeLastActionPress(state, false, 0).status == kActionOk);
}

}  // namespace
