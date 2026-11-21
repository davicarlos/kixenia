/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/gpu/register_file.h"
#include "xenia/gpu/register_index_plan.h"

namespace {

using xe::gpu::IsValidRegisterIndex;
using xe::gpu::RegisterFile;

TEST_CASE("IsValidRegisterIndex accepts the registers of the file", "[gpu]") {
  constexpr size_t kCount = RegisterFile::kRegisterCount;
  REQUIRE(IsValidRegisterIndex(0, kCount));
  REQUIRE(IsValidRegisterIndex(0x5002, kCount));
  REQUIRE(IsValidRegisterIndex(kCount - 1, kCount));
}

TEST_CASE("IsValidRegisterIndex refuses an index past the file", "[gpu]") {
  constexpr size_t kCount = RegisterFile::kRegisterCount;
  REQUIRE_FALSE(IsValidRegisterIndex(kCount, kCount));
  REQUIRE_FALSE(IsValidRegisterIndex(0x5004, kCount));
  // 16 GiB past the array.
  REQUIRE_FALSE(IsValidRegisterIndex(0xFFFFFFF0u, kCount));
  REQUIRE_FALSE(IsValidRegisterIndex(0xFFFFFFFFu, kCount));
}

}  // namespace
