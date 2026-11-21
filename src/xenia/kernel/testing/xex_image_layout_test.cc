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

#include "xenia/cpu/xex_image_layout.h"

namespace {

using xe::cpu::AddPageBytes;
using xe::cpu::BasicCompressionBlockCount;
using xe::cpu::CompressedBlockFits;
using xe::cpu::CompressedChunkFits;
using xe::cpu::CompressedChunkSizeFits;
using xe::cpu::PageDescriptorsFit;

TEST_CASE("BasicCompressionBlockCount counts the blocks after 8 bytes",
          "[xex]") {
  uint32_t count = 99;
  REQUIRE(BasicCompressionBlockCount(8, 100, &count));
  REQUIRE(count == 0);
  REQUIRE(BasicCompressionBlockCount(8 + 8 * 5, 100, &count));
  REQUIRE(count == 5);
}

TEST_CASE("BasicCompressionBlockCount refuses an info size under 8", "[xex]") {
  // (0 - 8) / 8 in 32 bits was 0x1FFFFFFF blocks.
  uint32_t count = 99;
  REQUIRE_FALSE(BasicCompressionBlockCount(0, 100, &count));
  REQUIRE_FALSE(BasicCompressionBlockCount(4, 100, &count));
  REQUIRE_FALSE(BasicCompressionBlockCount(7, 100, &count));
  REQUIRE(count == 99);
}

TEST_CASE("BasicCompressionBlockCount refuses blocks past the header",
          "[xex]") {
  uint32_t count = 0;
  REQUIRE_FALSE(BasicCompressionBlockCount(0x1000000, 64, &count));
  REQUIRE(BasicCompressionBlockCount(64, 64, &count));  // exactly the rest
  REQUIRE_FALSE(BasicCompressionBlockCount(65, 64, &count));
}

TEST_CASE("PageDescriptorsFit compares the table to the header", "[xex]") {
  REQUIRE(PageDescriptorsFit(0, 0));
  REQUIRE(PageDescriptorsFit(10, 40));
  REQUIRE_FALSE(PageDescriptorsFit(11, 40));
  // 0x40000000 * 4 wraps to 0 in 32 bits.
  REQUIRE_FALSE(PageDescriptorsFit(0x40000000u, 1024));
}

TEST_CASE("AddPageBytes sums the pages without wrapping", "[xex]") {
  uint32_t total = 0;
  REQUIRE(AddPageBytes(&total, 3, 0x10000));
  REQUIRE(AddPageBytes(&total, 1, 0x10000));
  REQUIRE(total == 0x40000);
  // 0x10000 pages of 0x10000 bytes are 2^32, which was 0.
  total = 0;
  REQUIRE_FALSE(AddPageBytes(&total, 0x10000, 0x10000));
  REQUIRE(total == 0);
  // Two sections of 2^31 each add up past 32 bits.
  REQUIRE(AddPageBytes(&total, 0x8000, 0x10000));
  REQUIRE_FALSE(AddPageBytes(&total, 0x8000, 0x10000));
  total = 0x10000000;
  REQUIRE_FALSE(AddPageBytes(&total, 0x10000, 0x10000));
  REQUIRE(total == 0x10000000);
}

TEST_CASE("CompressedBlockFits keeps a block inside the input", "[xex]") {
  REQUIRE(CompressedBlockFits(24, 0, 24));
  REQUIRE(CompressedBlockFits(100, 900, 1000));  // exactly at the end
  REQUIRE_FALSE(CompressedBlockFits(101, 900, 1000));
  // Under the 24 bytes of its own header, the loader stepped past its end.
  REQUIRE_FALSE(CompressedBlockFits(23, 0, 1000));
  REQUIRE_FALSE(CompressedBlockFits(0, 0, 1000));
  // The hash read 4 GiB.
  REQUIRE_FALSE(CompressedBlockFits(0xFFFFFFFFu, 0, 1000));
  // pos + size wraps in 32 bits.
  REQUIRE_FALSE(CompressedBlockFits(0xFFFFFF00u, 0x200, 0x100000000ull));
}

TEST_CASE("CompressedChunkFits keeps a chunk in its block and the buffer",
          "[xex]") {
  REQUIRE(CompressedChunkSizeFits(98, 100));
  REQUIRE_FALSE(CompressedChunkSizeFits(99, 100));
  // Inside both.
  REQUIRE(CompressedChunkFits(10, 100, 50, 0, 1000));
  // Touching the end of the block and of the buffer.
  REQUIRE(CompressedChunkFits(50, 100, 50, 950, 1000));
  // 0xFFFF bytes with 10 left in the block.
  REQUIRE_FALSE(CompressedChunkFits(90, 100, 0xFFFF, 0, 0x100000));
  // The chunks add up to more than the buffer: 2 bytes at its last byte.
  REQUIRE_FALSE(CompressedChunkFits(10, 100, 2, 999, 1000));
}

}  // namespace
