/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/avatar_award.h"

namespace {

using namespace xe::kernel::util::avatar_award;

// A synthetic asset id: mask 0x00000030, award index |index|, body |body| in
// the low nibble of byte 7 (with something in the high one), title 0x4D5309DF.
std::array<uint8_t, 16> AssetId(uint16_t index, uint8_t body) {
  return {0x00, 0x00, 0x00, 0x30, uint8_t(index >> 8), uint8_t(index),
          0xC1, uint8_t(0x40 | body), 0xCF, 0x8C, 0xED, 0xD9,
          0x4D, 0x53, 0x09, 0xDF};
}

}  // namespace

TEST_CASE("Avatar award: the asset id's fields", "[avatar_award]") {
  const auto id = AssetId(0x0102, 2);
  REQUIRE(AwardIndex(id.data()) == 0x0102);
  REQUIRE(BodyType(id.data()) == 2);
  REQUIRE(AssetTitleId(id.data()) == 0x4D5309DF);
}

TEST_CASE("Avatar award: the GPD key is title, index and body (0x81927A80)",
          "[avatar_award]") {
  REQUIRE(GpdKey(AssetId(0x0002, 1).data()) == 0x4D5309DF00020100ull);
  REQUIRE(GpdKey(AssetId(0x0002, 2).data()) == 0x4D5309DF00020200ull);
  REQUIRE(GpdKey(AssetId(0xFFFF, 3).data()) == 0x4D5309DFFFFF0300ull);
  // The high nibble of byte 7 stays out of the key.
  auto id = AssetId(5, 1);
  id[7] = 0xF1;
  REQUIRE(GpdKey(id.data()) == 0x4D5309DF00050100ull);
  // One key per body: the two definitions of an award don't collide.
  REQUIRE(GpdKey(AssetId(5, 1).data()) != GpdKey(AssetId(5, 2).data()));
}

TEST_CASE("Avatar award: legacy keys move to the xam's key", "[avatar_award]") {
  const auto id = AssetId(3, 2);
  REQUIRE(IsLegacyGpdKey(0x12345678));
  REQUIRE_FALSE(IsLegacyGpdKey(0x4D5309DF00030200ull));
  // The sync entries aren't legacy keys.
  REQUIRE_FALSE(IsLegacyGpdKey(0x100000000ull));
  REQUIRE_FALSE(IsLegacyGpdKey(0x200000000ull));

  const auto moved = MigratedGpdKey(0x8A1B2C3D, id.data());
  REQUIRE(moved.has_value());
  REQUIRE(*moved == 0x4D5309DF00030200ull);
  REQUIRE_FALSE(MigratedGpdKey(0x4D5309DF00030200ull, id.data()).has_value());
}

TEST_CASE("Avatar award: who can still be awarded (0x8192A454)",
          "[avatar_award]") {
  REQUIRE(CanAward(0));
  REQUIRE(CanAward(0x8));
  REQUIRE(CanAward(0x10000));
  REQUIRE_FALSE(CanAward(0x20000));
  REQUIRE_FALSE(CanAward(0x40000));
  REQUIRE_FALSE(CanAward(0x120008));
}

TEST_CASE("Avatar award: the flags of an award (0x8192A4A8)",
          "[avatar_award]") {
  REQUIRE(AwardedFlags(0x8, false) == 0x120008);
  REQUIRE(AwardedFlags(0x8, true) == 0x130008);
  REQUIRE(AwardedFlags(0, false) == 0x120000);
  REQUIRE(IsEarned(AwardedFlags(0, false)));
  REQUIRE_FALSE(CanAward(AwardedFlags(0, true)));
}

TEST_CASE("Avatar award: the record's time needs 0x10000 (0x8192D774)",
          "[avatar_award]") {
  const uint64_t time = 0x01D9000012345678ull;
  REQUIRE(RecordUnlockTime(AwardedFlags(0x8, true), time) == time);
  REQUIRE(RecordUnlockTime(AwardedFlags(0x8, false), 0) == 0);
  REQUIRE(RecordUnlockTime(AwardedFlags(0x8, false), time) == 0);
  REQUIRE(RecordUnlockTime(0x8, time) == 0);
}

TEST_CASE("Avatar award: earned entries without an image need one",
          "[avatar_award]") {
  REQUIRE(NeedsImage(AwardedFlags(0, false), false));
  REQUIRE_FALSE(NeedsImage(AwardedFlags(0, false), true));
  REQUIRE_FALSE(NeedsImage(0x8, false));
}

TEST_CASE("Avatar award: secret means no 0x8 flag", "[avatar_award]") {
  REQUIRE(IsSecret(0));
  REQUIRE(IsSecret(0x20000));
  REQUIRE_FALSE(IsSecret(0x8));
}

TEST_CASE("Avatar award: counts are per definition and body (0x81921130)",
          "[avatar_award]") {
  // Five awards, each for both bodies in two definitions, as the Kinect
  // Adventures packages are.
  BodyCounts possible;
  for (int i = 0; i < 5; ++i) {
    possible.Add(1);
    possible.Add(2);
  }
  REQUIRE(possible.all == 10);
  REQUIRE(possible.male == 5);
  REQUIRE(possible.female == 5);

  // One award, two definitions: two in all, one per body.
  BodyCounts earned;
  earned.Add(1);
  earned.Add(2);
  REQUIRE(earned.all == 2);
  REQUIRE(earned.male == 1);
  REQUIRE(earned.female == 1);

  // A definition for both bodies counts in both.
  BodyCounts both;
  both.Add(3);
  REQUIRE(both.all == 1);
  REQUIRE(both.male == 1);
  REQUIRE(both.female == 1);

  // Nothing for a body type of 0.
  BodyCounts none;
  none.Add(0);
  REQUIRE(none.all == 1);
  REQUIRE(none.male == 0);
  REQUIRE(none.female == 0);
}

TEST_CASE("Avatar award: enumeration goes from the last entry (0x8192A0F8)",
          "[avatar_award]") {
  const std::vector<int> stored = {1, 2, 3, 4};
  REQUIRE(EnumerationOrder(stored) == std::vector<int>({4, 3, 2, 1}));
  REQUIRE(EnumerationOrder(stored, 1) == std::vector<int>({3, 2, 1}));
  REQUIRE(EnumerationOrder(stored, 4).empty());
  REQUIRE(EnumerationOrder(stored, 9).empty());
  REQUIRE(EnumerationOrder(std::vector<int>()).empty());
}

TEST_CASE("Avatar award: the .acp header names the asset at 0x3E1",
          "[avatar_award]") {
  std::vector<uint8_t> header(0x400, 0);
  const auto id = AssetId(4, 1);
  std::memcpy(header.data() + 0x3E1, id.data(), 16);
  uint8_t out[16] = {};

  // No magic, no package.
  REQUIRE_FALSE(ReadAcpAssetId(header.data(), header.size(), out));

  for (const char* magic : {"PIRS", "LIVE", "CON "}) {
    std::memcpy(header.data(), magic, 4);
    std::memset(out, 0, sizeof(out));
    REQUIRE(ReadAcpAssetId(header.data(), header.size(), out));
    REQUIRE(std::memcmp(out, id.data(), 16) == 0);
  }

  // Too short to hold the id.
  REQUIRE_FALSE(ReadAcpAssetId(header.data(), 0x3F0, out));
  REQUIRE(ReadAcpAssetId(header.data(), 0x3F1, out));
}

TEST_CASE("Avatar award: package and icon names", "[avatar_award]") {
  REQUIRE(IsAcpName("00000030-0002-c142-cf8c-edd94d5309df.acp"));
  REQUIRE(IsAcpName("X.ACP"));
  REQUIRE_FALSE(IsAcpName(".acp"));
  REQUIRE_FALSE(IsAcpName("asset_V2.bin"));
  REQUIRE(IsAcpIconName("icon.png"));
  REQUIRE(IsAcpIconName("Icon.PNG"));
  REQUIRE_FALSE(IsAcpIconName("icon.png.bak"));
  REQUIRE_FALSE(IsAcpIconName("asset.bin"));
}

namespace {

TEST_CASE("Avatar award: wearing stamps the wearer (0x819827A4)",
          "[avatar_award]") {
  using namespace xe::kernel::util::avatar_award;
  std::vector<uint8_t> manifest(kManifestBytes, 0xEE);
  StampWearer(manifest.data(), 0x0009000012345678ull);
  const uint8_t xuid[8] = {0x00, 0x09, 0x00, 0x00, 0x12, 0x34, 0x56, 0x78};
  for (int i = 0; i < 8; ++i) {
    REQUIRE(manifest[0x380 + i] == xuid[i]);
  }
  for (int i = 0; i < 5; ++i) {
    REQUIRE(manifest[0x388 + i] == 0);
  }
  // The rest stays.
  REQUIRE(manifest[0x37F] == 0xEE);
  REQUIRE(manifest[0x38D] == 0xEE);
  REQUIRE(kManifestBytes == 1000);
}

}  // namespace
