/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/fsc_cache_count.h"

namespace {

using xe::kernel::util::FscCacheCounts;

TEST_CASE("FscSet/GetCacheElementCount: guarda por cache", "[fsc]") {
  FscCacheCounts c;
  REQUIRE(c.Set(0, 1, 256) == 0);  // título: tipo 0 vira o cache de título
  REQUIRE(c.Get(0, 1) == 256);
  REQUIRE(c.Get(1, 2) == 256);
  REQUIRE(c.Get(2, 1) == 64);  // sistema ainda com o valor do boot
  REQUIRE(c.Set(0, 2, 128) == 0);  // processo de sistema: cache de sistema
  REQUIRE(c.Get(2, 1) == 128);
  REQUIRE(c.Set(1, 1, 1024) == 0);
  REQUIRE(c.Set(1, 1, 0) == 0);
  REQUIRE(c.Get(1, 1) == 0);
}

TEST_CASE("FscSetCacheElementCount: limites e tipo inválido", "[fsc]") {
  FscCacheCounts c;
  REQUIRE(c.Set(0, 1, 1025) == 0xC000000D);
  REQUIRE(c.Get(0, 1) == 16);  // fica o valor inicial
  REQUIRE(c.Set(3, 1, 10) == 0xC000000D);
  REQUIRE(c.Get(3, 1) == 0);
}

TEST_CASE("FscGetCacheElementCount: valores iniciais do kernel 17559",
          "[fsc]") {
  FscCacheCounts c;
  REQUIRE(c.Get(1, 1) == 16);
  REQUIRE(c.Get(2, 1) == 64);
}

}  // namespace
