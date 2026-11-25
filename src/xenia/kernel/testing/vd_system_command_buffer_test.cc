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

#include "xenia/kernel/util/vd_system_command_buffer.h"

namespace {

using xe::kernel::util::VdSystemCommandBufferState;
constexpr uint32_t kSize = VdSystemCommandBufferState::kSlotSize;

static void Fill(uint8_t* buf, uint8_t value) { std::memset(buf, value, kSize); }

static bool AllEqual(const uint8_t* buf, uint8_t value) {
  for (uint32_t i = 0; i < kSize; ++i) {
    if (buf[i] != value) return false;
  }
  return true;
}

TEST_CASE("VdGetSystemCommandBuffer: sem Set entrega zeros e o id sobe de 2",
          "[vd_scb]") {
  VdSystemCommandBufferState s;
  uint8_t out[kSize];
  Fill(out, 0xEE);
  REQUIRE(s.Get(out) == 3);
  REQUIRE(AllEqual(out, 0));
  REQUIRE(s.Get(out) == 5);
  REQUIRE(AllEqual(out, 0));
}

TEST_CASE("VdQuerySystemCommandBuffer: sem endereço da GPU devolve 0",
          "[vd_scb]") {
  VdSystemCommandBufferState s;
  uint8_t out[kSize];
  Fill(out, 0xEE);
  REQUIRE(s.Query(1, out) == 0);
  REQUIRE(AllEqual(out, 0xEE));
}

TEST_CASE("VdQuerySystemCommandBuffer: pronto consome o slot como o Get",
          "[vd_scb]") {
  VdSystemCommandBufferState s;
  s.SetGpuIdentifierAddress(0x1000);
  uint8_t a[kSize];
  Fill(a, 0xA1);
  s.Set(a);
  REQUIRE(s.write_index() == 1);
  uint8_t out[kSize];
  Fill(out, 0);
  // marca[(1 + 1) % 3] = 1 (inicial); com a GPU em 1, (1-1) >= (1-1).
  REQUIRE(s.Query(1, out) == 1);
  REQUIRE(AllEqual(out, 0xA1));
  REQUIRE(s.last_id() == 3);
  REQUIRE(s.read_index() == 1);
  REQUIRE(s.mark(1) == 3);
}

TEST_CASE("VdQuerySystemCommandBuffer: GPU atrasada devolve 0 sem consumir",
          "[vd_scb]") {
  VdSystemCommandBufferState s;
  s.SetGpuIdentifierAddress(0x1000);
  uint8_t buf[kSize];
  Fill(buf, 0);
  s.Get(buf);  // last_id 3, marca[0] = 3
  s.Get(buf);  // last_id 5, marca[0] = 5
  s.Set(buf);  // escrita 1; consulta lê marca[2] = 1
  // (5 - 1) >= (5 - 0)? 4 >= 5: não.
  REQUIRE(s.Query(0, buf) == 0);
  REQUIRE(s.last_id() == 5);
}

TEST_CASE("VdQuerySystemCommandBuffer: marca zerada pelo Set devolve 0",
          "[vd_scb]") {
  VdSystemCommandBufferState s;
  s.SetGpuIdentifierAddress(0x1000);
  uint8_t buf[kSize];
  Fill(buf, 1);
  s.Set(buf);  // escrita 1
  s.Set(buf);  // escrita 2
  s.Set(buf);  // escrita 0
  REQUIRE(s.write_index() == 0);
  // Consulta lê marca[1], zerada pelo primeiro Set.
  REQUIRE(s.Query(0xFFFFFFFF, buf) == 0);
}

TEST_CASE("VdQuerySystemCommandBuffer: comparação sem sinal com volta",
          "[vd_scb]") {
  using xe::kernel::util::VdSystemCommandBufferReady;
  // last_id voltou a 1, marca de antes da volta (0xFFFFFFFF).
  REQUIRE(VdSystemCommandBufferReady(1, 0xFFFFFFFFu, 0xFFFFFFFFu) == 1);
  REQUIRE(VdSystemCommandBufferReady(1, 0xFFFFFFFFu, 1) == 1);
  REQUIRE(VdSystemCommandBufferReady(1, 0xFFFFFFFFu, 0xFFFFFFFDu) == 0);
  // Com sinal, 0x80000001 - 1 seria negativo; sem sinal, pronto.
  REQUIRE(VdSystemCommandBufferReady(0x80000003u, 0x80000001u, 0x80000001u) ==
          1);
  REQUIRE(VdSystemCommandBufferReady(0x80000003u, 0x80000001u, 0x7FFFFFFFu) ==
          0);
}

TEST_CASE("VdGetSystemCommandBuffer: avança um slot por chamada", "[vd_scb]") {
  VdSystemCommandBufferState s;
  uint8_t a[kSize], b[kSize], out[kSize];
  Fill(a, 0xA1);
  Fill(b, 0xB2);
  s.Set(a);
  s.Set(b);
  s.Get(out);
  REQUIRE(AllEqual(out, 0xA1));
  s.Get(out);
  REQUIRE(AllEqual(out, 0xB2));
  s.Get(out);  // sem Set nova repete o último slot
  REQUIRE(AllEqual(out, 0xB2));
}

}  // namespace
