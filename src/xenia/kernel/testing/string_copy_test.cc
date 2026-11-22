/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/string_copy.h"

namespace {

using xe::kernel::util::PlanAnsiCopy;
using xe::kernel::util::UnicodeCopyBytes;

TEST_CASE("PlanAnsiCopy with no capacity copies and writes nothing", "[rtl]") {
  // capacity - 1 in 32 bits was 0xFFFFFFFF, and the terminator went to -1.
  const auto plan = PlanAnsiCopy(3, 0);
  REQUIRE(plan.copy_bytes == 0);
  REQUIRE(plan.terminator_index == SIZE_MAX);
  REQUIRE(plan.length == 0);
  REQUIRE(plan.overflow);
}

TEST_CASE("PlanAnsiCopy cuts the string to leave room for the terminator",
          "[rtl]") {
  auto plan = PlanAnsiCopy(3, 1);
  REQUIRE(plan.copy_bytes == 0);
  REQUIRE(plan.terminator_index == 0);
  REQUIRE(plan.length == 0);
  REQUIRE(plan.overflow);

  plan = PlanAnsiCopy(3, 3);
  REQUIRE(plan.copy_bytes == 2);
  REQUIRE(plan.terminator_index == 2);
  REQUIRE(plan.length == 2);
  REQUIRE(plan.overflow);
}

TEST_CASE("PlanAnsiCopy copies the whole string when it fits", "[rtl]") {
  auto plan = PlanAnsiCopy(3, 4);
  REQUIRE(plan.copy_bytes == 4);  // with its terminator
  REQUIRE(plan.terminator_index == SIZE_MAX);
  REQUIRE(plan.length == 3);
  REQUIRE_FALSE(plan.overflow);

  plan = PlanAnsiCopy(3, 100);
  REQUIRE(plan.copy_bytes == 4);
  REQUIRE(plan.length == 3);
  REQUIRE_FALSE(plan.overflow);

  plan = PlanAnsiCopy(0, 1);
  REQUIRE(plan.copy_bytes == 1);
  REQUIRE_FALSE(plan.overflow);
}

TEST_CASE("PlanAnsiCopy never copies past the capacity", "[rtl]") {
  for (size_t size : {size_t(0), size_t(1), size_t(7), size_t(0xFFFE)}) {
    for (size_t capacity : {size_t(0), size_t(1), size_t(2), size_t(8),
                            size_t(0xFFFF)}) {
      const auto plan = PlanAnsiCopy(size, capacity);
      REQUIRE(plan.copy_bytes <= capacity);
      if (plan.terminator_index != SIZE_MAX) {
        REQUIRE(plan.terminator_index < capacity);
      }
    }
  }
}

TEST_CASE("UnicodeToAnsiBytes is a byte per character", "[rtl]") {
  // UTF-8 made two bytes of U+00E9 and three of U+20AC.
  REQUIRE(xe::kernel::util::UnicodeToAnsiBytes(u"abc") == "abc");
  REQUIRE(xe::kernel::util::UnicodeToAnsiBytes(u"\u00e9") == std::string("\xe9"));
  REQUIRE(xe::kernel::util::UnicodeToAnsiBytes(u"\u20ac") == "?");
  REQUIRE(xe::kernel::util::UnicodeToAnsiBytes(u"a\u0100b") == "a?b");
  REQUIRE(xe::kernel::util::UnicodeToAnsiBytes(u"").empty());
}

TEST_CASE("UnicodeCopyBytes is in bytes and not doubled", "[rtl]") {
  // maximum 8 and length 8 copied 16 bytes: 8 past each string.
  REQUIRE(UnicodeCopyBytes(8, 8) == 8);
  REQUIRE(UnicodeCopyBytes(4, 10) == 4);
  REQUIRE(UnicodeCopyBytes(10, 4) == 4);
  REQUIRE(UnicodeCopyBytes(0, 4) == 0);
}

}  // namespace
