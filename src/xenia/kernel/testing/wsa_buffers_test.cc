/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <cstdint>
#include <vector>

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/wsa_buffers.h"

namespace {

using xe::kernel::util::kMaxWsaBuffers;
using xe::kernel::util::SumWsaBufferLengths;

TEST_CASE("SumWsaBufferLengths adds up the buffers", "[net]") {
  const uint32_t lengths[] = {10, 20, 0, 30};
  uint32_t total = 99;
  REQUIRE(SumWsaBufferLengths(lengths, 4, &total));
  REQUIRE(total == 60);
}

TEST_CASE("SumWsaBufferLengths refuses a count that makes no sense", "[net]") {
  const uint32_t lengths[] = {1};
  uint32_t total = 99;
  REQUIRE_FALSE(SumWsaBufferLengths(lengths, 0, &total));
  // 4 billion buffers were looped over.
  REQUIRE_FALSE(SumWsaBufferLengths(lengths, 0xFFFFFFFFu, &total));
  REQUIRE_FALSE(SumWsaBufferLengths(lengths, kMaxWsaBuffers + 1, &total));
  REQUIRE(total == 99);
}

TEST_CASE("SumWsaBufferLengths doesn't wrap around in 32 bits", "[net]") {
  // 0x80000000 + 0x80000010 is 0x10 in 32 bits, a copy of 0x10 bytes reserved
  // for 4 GiB of data.
  const uint32_t lengths[] = {0x80000000u, 0x80000010u};
  uint32_t total = 99;
  REQUIRE_FALSE(SumWsaBufferLengths(lengths, 2, &total));
  REQUIRE(total == 99);
  const uint32_t exact[] = {0xFFFFFFFFu};
  REQUIRE(SumWsaBufferLengths(exact, 1, &total));
  REQUIRE(total == 0xFFFFFFFFu);
}

TEST_CASE("SumWsaBufferLengths accepts the most buffers", "[net]") {
  std::vector<uint32_t> lengths(kMaxWsaBuffers, 1);
  uint32_t total = 0;
  REQUIRE(SumWsaBufferLengths(lengths.data(), kMaxWsaBuffers, &total));
  REQUIRE(total == kMaxWsaBuffers);
}

}  // namespace
