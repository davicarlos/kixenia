/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <cstdint>

#include "third_party/catch/include/catch.hpp"

#include "xenia/base/ring_buffer.h"

namespace xe {
namespace base {
namespace test {

TEST_CASE("RingBuffer::AdvanceRead stays inside the ring", "[ring]") {
  uint8_t buffer[16] = {};
  RingBuffer ring(buffer, sizeof(buffer));

  SECTION("a count of the ring or more wraps instead of leaving it") {
    // 100 from 0 left the offset at 100 - 16 = 84, outside a ring of 16.
    ring.AdvanceRead(100);
    REQUIRE(ring.read_offset() == 100 % 16);
  }

  SECTION("a count past the end from the middle") {
    ring.AdvanceRead(8);
    REQUIRE(ring.read_offset() == 8);
    // 8 + 40 = 48 = 3 * 16: back at the start. It left 32.
    ring.AdvanceRead(40);
    REQUIRE(ring.read_offset() == 0);
  }

  SECTION("the offset is always inside the ring") {
    for (size_t count = 0; count <= 100; ++count) {
      ring.AdvanceRead(count);
      REQUIRE(ring.read_offset() < ring.capacity());
    }
  }

  SECTION("a count that is fine keeps its meaning") {
    ring.AdvanceRead(15);
    REQUIRE(ring.read_offset() == 15);
    ring.AdvanceRead(1);
    REQUIRE(ring.read_offset() == 0);
    ring.AdvanceRead(3);
    ring.AdvanceRead(13);
    REQUIRE(ring.read_offset() == 0);
    // A whole ring leaves the offset where it was.
    ring.AdvanceRead(5);
    ring.AdvanceRead(16);
    REQUIRE(ring.read_offset() == 5);
  }
}

TEST_CASE("RingBuffer::AdvanceWrite stays inside the ring", "[ring]") {
  uint8_t buffer[16] = {};
  RingBuffer ring(buffer, sizeof(buffer));

  ring.AdvanceWrite(100);
  REQUIRE(ring.write_offset() == 100 % 16);
  for (size_t count = 0; count <= 100; ++count) {
    ring.AdvanceWrite(count);
    REQUIRE(ring.write_offset() < ring.capacity());
  }
  ring.AdvanceWrite(15);
  const auto before = ring.write_offset();
  ring.AdvanceWrite(16);
  REQUIRE(ring.write_offset() == before);
}

TEST_CASE("RingBuffer with no capacity ignores an advance", "[ring]") {
  uint8_t buffer[1] = {};
  RingBuffer ring(buffer, 0);
  ring.AdvanceRead(5);
  ring.AdvanceWrite(5);
  REQUIRE(ring.read_offset() == 0);
  REQUIRE(ring.write_offset() == 0);
}

}  // namespace test
}  // namespace base
}  // namespace xe
