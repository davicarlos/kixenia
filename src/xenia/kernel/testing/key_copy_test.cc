/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/key_copy.h"

namespace {

using xe::kernel::util::KeyBytesToCopy;

TEST_CASE("KeyBytesToCopy never copies more than the key", "[crypt]") {
  for (size_t key_size : {size_t(12), size_t(16), size_t(0x110)}) {
    for (uint32_t requested :
         {0u, 1u, uint32_t(key_size - 1), uint32_t(key_size),
          uint32_t(key_size + 1), 0x1000u, 0x7FFFFFFFu, 0xFFFFFFFFu}) {
      REQUIRE(KeyBytesToCopy(key_size, requested) <= key_size);
      REQUIRE(KeyBytesToCopy(key_size, requested) <= requested);
    }
  }
}

TEST_CASE("KeyBytesToCopy gives the whole key when the buffer is larger",
          "[crypt]") {
  REQUIRE(KeyBytesToCopy(12, 0x1000) == 12);
  REQUIRE(KeyBytesToCopy(12, 0xFFFFFFFFu) == 12);
  REQUIRE(KeyBytesToCopy(16, 16) == 16);
}

TEST_CASE("KeyBytesToCopy gives what was asked when it is less than the key",
          "[crypt]") {
  REQUIRE(KeyBytesToCopy(16, 15) == 15);
  REQUIRE(KeyBytesToCopy(16, 0) == 0);
}

}  // namespace
