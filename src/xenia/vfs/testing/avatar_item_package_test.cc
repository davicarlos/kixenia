/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "third_party/catch/include/catch.hpp"

#include "xenia/vfs/avatar_item_package.h"

namespace xe::vfs::test {

// The five avatar items of The Gunstringer, extracted from its AvatarAwards
// package into a directory the test is told about (XENIA_AVATAR_ITEMS); without
// it the tests that read a package are skipped.
namespace {
std::filesystem::path ItemDir() {
  const char* dir = std::getenv("XENIA_AVATAR_ITEMS");
  return dir ? std::filesystem::path(dir) : std::filesystem::path();
}
void IdFromGuidName(const std::string& name, uint8_t id[16]) {
  // 00000030-0002-c142-cf8c-edd94d5309df, the bytes in the order written.
  std::string hex;
  for (char c : name.substr(0, 36)) {
    if (c != '-') hex += c;
  }
  for (int i = 0; i < 16; ++i) {
    id[i] = uint8_t(std::stoi(hex.substr(i * 2, 2), nullptr, 16));
  }
}
}  // namespace

TEST_CASE("LooksLikeStrb wants the magic, the version and the format GUID",
          "[avatar]") {
  std::vector<uint8_t> data(0x40, 0);
  REQUIRE_FALSE(LooksLikeStrb(data));
  std::memcpy(data.data(), kStrbMagic, 4);
  data[4] = 1;
  REQUIRE_FALSE(LooksLikeStrb(data));  // no GUID yet
  std::memcpy(data.data() + 6, kStrbFormatGuid, 16);
  REQUIRE(LooksLikeStrb(data));
  data[4] = 2;
  REQUIRE_FALSE(LooksLikeStrb(data));
  data[4] = 1;
  data[6] ^= 1;
  REQUIRE_FALSE(LooksLikeStrb(data));
  REQUIRE_FALSE(LooksLikeStrb(std::vector<uint8_t>(10, 0)));
}

TEST_CASE("ReadAvatarItemStrb reads the item a package holds", "[avatar]") {
  const auto dir = ItemDir();
  if (dir.empty() || !std::filesystem::exists(dir)) {
    WARN("XENIA_AVATAR_ITEMS not set: package test skipped");
    return;
  }
  size_t found = 0;
  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    if (entry.path().extension() != ".acp") continue;
    uint8_t id[16];
    IdFromGuidName(entry.path().filename().string(), id);
    // The id the package header names is the one in its file name.
    uint8_t header_id[16];
    REQUIRE(ReadAvatarItemAssetId(entry.path(), header_id));
    REQUIRE(std::memcmp(id, header_id, 16) == 0);

    std::vector<uint8_t> strb;
    REQUIRE(ReadAvatarItemStrb(entry.path(), id, &strb));
    REQUIRE(LooksLikeStrb(strb));
    ++found;

    // Another item's id is not this package.
    uint8_t other[16];
    std::memcpy(other, id, 16);
    other[1] ^= 0xFF;
    std::vector<uint8_t> none;
    REQUIRE_FALSE(ReadAvatarItemStrb(entry.path(), other, &none));
    REQUIRE(none.empty());
  }
  REQUIRE(found > 0);
}

TEST_CASE("ReadAvatarItemStrb refuses what is not a package", "[avatar]") {
  uint8_t id[16] = {};
  std::vector<uint8_t> out;
  REQUIRE_FALSE(ReadAvatarItemStrb("/nonexistent/package", id, &out));
}

}  // namespace xe::vfs::test
