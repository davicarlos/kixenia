/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/rwlock_release.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("ExReleaseReadWriteLock: ultimo dono sem ninguem esperando",
          "[rwlock]") {
  RwLockCounts c{0, 0, 0, 0};  // um escritor dentro
  auto p = ReleaseReadWriteLock(c);
  REQUIRE(p.wake == RwLockWake::kNone);
  REQUIRE(c.lock_count == -1);
  REQUIRE(c.readers_entry == 0);
}

TEST_CASE("ExReleaseReadWriteLock: escritor passa a vez a escritor",
          "[rwlock]") {
  // Um escritor dentro e outro esperando: lock_count 1, writers_waiting 1.
  RwLockCounts c{1, 1, 0, 0};
  auto p = ReleaseReadWriteLock(c);
  REQUIRE(p.wake == RwLockWake::kWriter);
  REQUIRE(c.writers_waiting == 0);
  REQUIRE(c.readers_entry == 0);  // não vira 0xFFFFFFFF
  REQUIRE(c.lock_count == 0);
}

TEST_CASE("ExReleaseReadWriteLock: escritor libera leitores esperando",
          "[rwlock]") {
  RwLockCounts c{3, 0, 3, 0};
  auto p = ReleaseReadWriteLock(c);
  REQUIRE(p.wake == RwLockWake::kReaders);
  REQUIRE(p.readers == 3);
  REQUIRE(c.readers_entry == 3);
  REQUIRE(c.readers_waiting == 0);
}

TEST_CASE("ExReleaseReadWriteLock: ultimo leitor acorda escritor",
          "[rwlock]") {
  RwLockCounts c{1, 1, 0, 1};
  auto p = ReleaseReadWriteLock(c);
  REQUIRE(p.wake == RwLockWake::kWriter);
  REQUIRE(c.readers_entry == 0);
  REQUIRE(c.writers_waiting == 0);
}

TEST_CASE("ExReleaseReadWriteLock: leitor com outros leitores dentro",
          "[rwlock]") {
  RwLockCounts c{1, 0, 0, 2};
  auto p = ReleaseReadWriteLock(c);
  REQUIRE(p.wake == RwLockWake::kNone);
  REQUIRE(c.readers_entry == 1);
}

}  // namespace
