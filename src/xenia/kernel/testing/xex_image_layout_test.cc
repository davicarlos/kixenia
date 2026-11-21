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

}  // namespace
