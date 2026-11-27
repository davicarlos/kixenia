/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/encrypted_memory_free.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("NtFreeEncryptedMemory: libera pela base", "[encmem]") {
  REQUIRE(EncryptedMemoryFreeStatus(0, 0x8C010000, true, 0x8C010000) == 0);
  // Arredonda para a granularidade antes de comparar com a base.
  REQUIRE(EncryptedMemoryFreeStatus(1, 0x8C010123, true, 0x8C010000) == 0);
}

TEST_CASE("NtFreeEncryptedMemory: erros do 17559", "[encmem]") {
  REQUIRE(EncryptedMemoryFreeStatus(3, 0x8C010000, true, 0x8C010000) ==
          kEncryptedFreeInvalidParameter);
  REQUIRE(EncryptedMemoryFreeStatus(0, 0x82000000, true, 0x82000000) ==
          kEncryptedFreeInvalidParameter);
  REQUIRE(EncryptedMemoryFreeStatus(0, 0x90000000, true, 0x90000000) ==
          kEncryptedFreeInvalidParameter);
  REQUIRE(EncryptedMemoryFreeStatus(0, 0x8C010000, false, 0) ==
          kEncryptedFreeNotAllocated);
  REQUIRE(EncryptedMemoryFreeStatus(0, 0x8C020000, true, 0x8C010000) ==
          kEncryptedFreeNotAtBase);
}

}  // namespace
