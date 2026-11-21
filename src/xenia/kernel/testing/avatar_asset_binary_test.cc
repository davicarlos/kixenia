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

#include "xenia/kernel/util/avatar_asset_binary.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("The source of an asset binary is the nibble of id[6]", "[avatar]") {
  uint8_t id[16] = {};
  id[6] = 0x00;
  REQUIRE(ClassifyAssetBinarySource(id, 0) == AssetBinarySource::kStockNotBuilt);
  // The id of Gunstringer's items: c1 and f1 are nibble 1.
  id[6] = 0xC1;
  REQUIRE(ClassifyAssetBinarySource(id, 0) == AssetBinarySource::kInstalled);
  id[6] = 0xF1;
  REQUIRE(ClassifyAssetBinarySource(id, 0) == AssetBinarySource::kInstalled);
  id[6] = 0x02;
  REQUIRE(ClassifyAssetBinarySource(id, 0) == AssetBinarySource::kInstalled);
}

TEST_CASE("The other nibbles are not found, including the title's own",
          "[avatar]") {
  uint8_t id[16] = {};
  for (uint8_t nibble = 3; nibble <= 0xF; ++nibble) {
    id[6] = nibble;
    REQUIRE(ClassifyAssetBinarySource(id, 0) == AssetBinarySource::kNotFound);
  }
}

TEST_CASE("The flag skips the installed source", "[avatar]") {
  uint8_t id[16] = {};
  id[6] = 0x01;
  REQUIRE(ClassifyAssetBinarySource(id, kAssetBinarySkipInstalled) ==
          AssetBinarySource::kNotFound);
  // The stock source is not what the flag skips.
  id[6] = 0x00;
  REQUIRE(ClassifyAssetBinarySource(id, kAssetBinarySkipInstalled) ==
          AssetBinarySource::kStockNotBuilt);
}

TEST_CASE("The asset is copied only when the buffer holds it", "[avatar]") {
  auto plan = PlanAssetBinaryCopy(59776, 59776);
  REQUIRE(plan.copy);
  REQUIRE(plan.result == 0);
  plan = PlanAssetBinaryCopy(59776, 0x100000);
  REQUIRE(plan.copy);
  // One byte short: nothing is copied, and the xam's error is not a size.
  plan = PlanAssetBinaryCopy(59776, 59775);
  REQUIRE_FALSE(plan.copy);
  REQUIRE(plan.result == kAvatarEOutOfMemory);
  plan = PlanAssetBinaryCopy(1, 0);
  REQUIRE_FALSE(plan.copy);
}

}  // namespace
