/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <cstring>

#include "xenia/kernel/util/xekeys_title_slots.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XeKeysSetKey: slots de título exigem 16 bytes", "[xekeys]") {
  XeKeysTitleSlots slots;
  uint8_t key[16];
  for (int i = 0; i < 16; ++i) key[i] = uint8_t(i + 1);
  REQUIRE(slots.SetKey(0xE0, key, 8) == kXeKeysStatusBadSize);
  REQUIRE(slots.SetKey(0xE0, key, 16) == kXeKeysStatusSuccess);
  REQUIRE(slots.SetKey(0xE7, key, 16) == kXeKeysStatusSuccess);
  uint8_t out[16] = {};
  REQUIRE(slots.GetTitleKey(0xE0, out));
  REQUIRE(std::memcmp(out, key, 16) == 0);
}

TEST_CASE("XeKeysSetKey: 0xF0 zera os slots; ids desconhecidos", "[xekeys]") {
  XeKeysTitleSlots slots;
  uint8_t key[16];
  std::memset(key, 0xAB, 16);
  slots.SetKey(0xE3, key, 16);
  REQUIRE(slots.SetKey(0xF0, nullptr, 0) == kXeKeysStatusSuccess);
  uint8_t out[16];
  std::memset(out, 0xFF, 16);
  REQUIRE(slots.GetTitleKey(0xE3, out));
  for (int i = 0; i < 16; ++i) REQUIRE(out[i] == 0);
  REQUIRE(slots.SetKey(0xE8, key, 16) == kXeKeysStatusBadKeyId);
  REQUIRE(slots.SetKey(0x1D, key, 16) == kXeKeysStatusKeyNotAllowed);
  REQUIRE_FALSE(slots.GetTitleKey(0xE8, out));
}

TEST_CASE("XeKeysAesCbc/QwNeRsaPrvCrypt: tamanhos", "[xekeys]") {
  REQUIRE(XeKeysAesSizeStatus(16) == kXeKeysStatusSuccess);
  REQUIRE(XeKeysAesSizeStatus(15) == kXeKeysStatusBadSize);
  REQUIRE(XeKeysRsaBlockSize(0x1D0) == 0x80);
  REQUIRE(XeKeysRsaBlockSize(0x390) == 0x100);
  REQUIRE(XeKeysRsaBlockSize(0x10) == 0);
  REQUIRE(IsXeKeysVaultAesKey(0x19));
  REQUIRE(IsXeKeysVaultAesKey(0x1D));
  REQUIRE(IsXeKeysVaultAesKey(0x32));
  REQUIRE_FALSE(IsXeKeysVaultAesKey(0x14));
  REQUIRE_FALSE(IsXeKeysVaultAesKey(0x18));
  REQUIRE_FALSE(IsXeKeysVaultAesKey(0x33));
}

}  // namespace
