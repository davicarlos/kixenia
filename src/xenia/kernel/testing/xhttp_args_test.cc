/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/xhttp_args.h"

namespace {

using xe::kernel::util::kXHttpFlagAsync;
using xe::kernel::util::ValidXHttpOpenArgs;

TEST_CASE("ValidXHttpOpenArgs accepts the asynchronous open", "[net]") {
  for (uint32_t access_type : {0u, 1u, 3u}) {
    REQUIRE(ValidXHttpOpenArgs(access_type, false, kXHttpFlagAsync));
  }
}

TEST_CASE("ValidXHttpOpenArgs refuses an access type that isn't one", "[net]") {
  REQUIRE_FALSE(ValidXHttpOpenArgs(2, false, kXHttpFlagAsync));
  REQUIRE_FALSE(ValidXHttpOpenArgs(4, false, kXHttpFlagAsync));
  REQUIRE_FALSE(ValidXHttpOpenArgs(0xFFFFFFFFu, false, kXHttpFlagAsync));
}

TEST_CASE("ValidXHttpOpenArgs refuses a proxy bypass", "[net]") {
  REQUIRE_FALSE(ValidXHttpOpenArgs(0, true, kXHttpFlagAsync));
}

TEST_CASE("ValidXHttpOpenArgs wants the async flag and no other", "[net]") {
  // Without it: the Xbox 360 does no synchronous XHTTP.
  REQUIRE_FALSE(ValidXHttpOpenArgs(0, false, 0));
  // With any other bit.
  REQUIRE_FALSE(ValidXHttpOpenArgs(0, false, kXHttpFlagAsync | 1));
  REQUIRE_FALSE(ValidXHttpOpenArgs(0, false, kXHttpFlagAsync | 0x80000000u));
  REQUIRE_FALSE(ValidXHttpOpenArgs(0, false, 0x20000000));
}

}  // namespace
