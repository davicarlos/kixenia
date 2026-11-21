/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <array>
#include <cstdint>
#include <cstring>

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/avatar_manifest.h"

namespace {

using namespace xe::kernel::util::avatar_manifest;

using Manifest = std::array<uint8_t, 0x3E8>;

// A record with a recognizable id and a mask.
std::array<uint8_t, 0x20> Record(uint8_t tag, uint16_t mask) {
  std::array<uint8_t, 0x20> r = {};
  r[0] = tag;  // never the null id
  r[15] = tag;
  r[0x10] = uint8_t(mask >> 8);
  r[0x11] = uint8_t(mask);
  return r;
}

void Put(Manifest& m, uint32_t offset, const std::array<uint8_t, 0x20>& r) {
  std::memcpy(m.data() + offset, r.data(), 0x20);
}

uint8_t TagAt(const Manifest& m, uint32_t part) {
  return m[kParts + part * 0x20];
}

TEST_CASE("A part is added to an avatar that has none", "[avatar]") {
  Manifest m = {};
  const auto hat = Record(0x41, 0x4);
  REQUIRE(ApplyPartRecord(m.data(), hat.data()) == 0);
  REQUIRE(CountParts(m.data()) == 1);
  REQUIRE(TagAt(m, 0) == 0x41);
}

TEST_CASE("A part replaces the ones that share a component", "[avatar]") {
  Manifest m = {};
  Put(m, kParts + 0 * 0x20, Record(1, 0x8));
  Put(m, kParts + 1 * 0x20, Record(2, 0x30));  // two components, 0x10 and 0x20
  Put(m, kParts + 2 * 0x20, Record(3, 0x4));
  // A part on 0x10 takes the one that covers 0x10 and 0x20 away.
  const auto shirt = Record(9, 0x10);
  REQUIRE(ApplyPartRecord(m.data(), shirt.data()) == 0);
  // 1 and 3 stay in order, then the new one; 0x20 had no default, so is bare.
  REQUIRE(TagAt(m, 0) == 1);
  REQUIRE(TagAt(m, 1) == 3);
  REQUIRE(TagAt(m, 2) == 9);
}

TEST_CASE("A part with exactly a required category's mask becomes its default",
          "[avatar]") {
  Manifest m = {};
  const auto shoes = Record(7, 0x20);
  REQUIRE(ApplyPartRecord(m.data(), shoes.data()) == 0);
  // Category 0x20 is the first required one.
  REQUIRE(m[kDefaultParts + 0 * 0x20] == 7);
  // A mask that is not exactly one doesn't.
  Manifest n = {};
  const auto both = Record(8, 0x30);
  REQUIRE(ApplyPartRecord(n.data(), both.data()) == 0);
  REQUIRE(n[kDefaultParts + 0 * 0x20] == 0);
}

TEST_CASE("A category nothing covers gets its default back", "[avatar]") {
  Manifest m = {};
  Put(m, kDefaultParts + 1 * 0x20, Record(0x55, 0x10));  // default for 0x10
  Put(m, kParts, Record(2, 0x10));                       // worn on 0x10
  // A part on 0x10 and 0x20 takes it off; 0x10 is covered by the new part.
  const auto both = Record(9, 0x30);
  REQUIRE(ApplyPartRecord(m.data(), both.data()) == 0);
  REQUIRE(CountParts(m.data()) == 1);
  // A part on 0x8 takes nothing off, and 0x10 is still uncovered: the default
  // comes back (the part is in the list before it).
  Manifest n = {};
  Put(n, kDefaultParts + 1 * 0x20, Record(0x55, 0x10));
  const auto hair = Record(3, 0x8);
  REQUIRE(ApplyPartRecord(n.data(), hair.data()) == 0);
  REQUIRE(TagAt(n, 0) == 3);
  REQUIRE(TagAt(n, 1) == 0x55);
}

TEST_CASE("A full manifest refuses another part", "[avatar]") {
  Manifest m = {};
  for (uint32_t i = 0; i < kMaxParts; ++i) {
    // Each on its own component, none sharing.
    Put(m, kParts + i * 0x20, Record(uint8_t(i + 1), uint16_t(0x1000 << (i % 4))));
  }
  // Masks repeat, so make them distinct for this test.
  for (uint32_t i = 0; i < kMaxParts; ++i) {
    m[kParts + i * 0x20 + 0x10] = 0;
    m[kParts + i * 0x20 + 0x11] = 0;
  }
  REQUIRE(CountParts(m.data()) == kMaxParts);
  const auto extra = Record(0x70, 0x4);
  REQUIRE(ApplyPartRecord(m.data(), extra.data()) == kEFail);
  REQUIRE(CountParts(m.data()) == kMaxParts);
}

TEST_CASE("Removing the shared parts first makes room when it was full",
          "[avatar]") {
  Manifest m = {};
  for (uint32_t i = 0; i < kMaxParts; ++i) {
    Put(m, kParts + i * 0x20, Record(uint8_t(i + 1), 0x4));  // all on 0x4
  }
  const auto hat = Record(0x70, 0x4);
  REQUIRE(ApplyPartRecord(m.data(), hat.data()) == 0);
  REQUIRE(CountParts(m.data()) == 1);
  REQUIRE(TagAt(m, 0) == 0x70);
}

}  // namespace
