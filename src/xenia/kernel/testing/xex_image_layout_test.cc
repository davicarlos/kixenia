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
using xe::cpu::DeltaPatchEntryFits;
using xe::cpu::ImageMoveFits;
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

TEST_CASE("DeltaPatchEntryFits keeps an entry inside the patch and image",
          "[xex]") {
  constexpr uint64_t kDest = 0x10000;
  constexpr uint32_t kWindow = 0x8000;
  // A fill with zeros, and a move, inside.
  REQUIRE(DeltaPatchEntryFits(0, 12, 0, 0xFF00, 0x100, 0, kDest, kWindow));
  REQUIRE(DeltaPatchEntryFits(0, 12, 0x100, 0x200, 0x100, 1, kDest, kWindow));
  // A delta with its data: the header is 12 bytes, then compressed_len.
  REQUIRE(DeltaPatchEntryFits(0, 12 + 20, 0x100, 0x200, 0x100, 20, kDest,
                              kWindow));
  // The zeros that end the list.
  REQUIRE(DeltaPatchEntryFits(0, 12, 0, 0, 0, 0, kDest, kWindow));
}

TEST_CASE("DeltaPatchEntryFits refuses what the file points outside",
          "[xex]") {
  constexpr uint64_t kDest = 0x10000;
  constexpr uint32_t kWindow = 0x8000;
  // new_addr 0xFFFF0000 with 0xFFFF bytes zeroed host memory.
  REQUIRE_FALSE(
      DeltaPatchEntryFits(0, 12, 0, 0xFFFF0000u, 0xFFFF, 0, kDest, kWindow));
  // One byte past the image, written and read.
  REQUIRE_FALSE(DeltaPatchEntryFits(0, 12, 0, 0xFF01, 0x100, 0, kDest, kWindow));
  REQUIRE_FALSE(DeltaPatchEntryFits(0, 12, 0xFF01, 0, 0x100, 1, kDest, kWindow));
  // The data of a delta is past the end of the patch.
  REQUIRE_FALSE(
      DeltaPatchEntryFits(0, 20, 0, 0, 0x100, 20, kDest, kWindow));
  // The header is.
  REQUIRE_FALSE(DeltaPatchEntryFits(4, 12, 0, 0, 0, 0, kDest, kWindow));
  // More bytes than the window: window_size - length wrapped around.
  REQUIRE_FALSE(DeltaPatchEntryFits(0, 12 + 20, 0, 0, 0x9000, 20, kDest,
                                    kWindow));
  // The sum wraps in 32 bits.
  REQUIRE_FALSE(
      DeltaPatchEntryFits(0, 12, 0, 0xFFFFFFF0u, 0x20, 0, kDest, kWindow));
}

TEST_CASE("ImageMoveFits keeps both ends inside the image", "[xex]") {
  REQUIRE(ImageMoveFits(0x1000, 0x2000, 0x1000, 0x10000));
  REQUIRE(ImageMoveFits(0, 0xF000, 0x1000, 0x10000));  // exactly at the end
  REQUIRE_FALSE(ImageMoveFits(0, 0xF001, 0x1000, 0x10000));
  REQUIRE_FALSE(ImageMoveFits(0xF001, 0, 0x1000, 0x10000));
  REQUIRE_FALSE(ImageMoveFits(0xFFFFFFF0u, 0, 0x20, 0x10000));
}

}  // namespace
