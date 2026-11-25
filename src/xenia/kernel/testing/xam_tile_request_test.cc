/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <vector>

#include "xenia/kernel/util/xam_tile_request.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("XamReadTileToTexture: retornos do xam 17559", "[tile]") {
  REQUIRE(XamReadTileResult(0, true) == 997);
  REQUIRE(XamReadTileResult(0, false) == 0);
  REQUIRE(XamReadTileResult(0x800703E5, true) == 997);
  REQUIRE(XamReadTileResult(0x800703E5, false) == 1627);
  REQUIRE(XamReadTileResult(0x80004005, true) == 1627);
  REQUIRE(XamReadTileResult(0x80004005, false) == 1627);
}

TEST_CASE("XamReadTileToTexture: cópia respeita stride e altura", "[tile]") {
  // Imagem 2x3 (8 bytes por linha) num buffer de stride 12 e 2 linhas.
  std::vector<uint8_t> image(2 * 3 * 4);
  for (size_t i = 0; i < image.size(); ++i) image[i] = uint8_t(i + 1);
  std::vector<uint8_t> buffer(12 * 2 + 4, 0xEE);
  CopyTileRows(image.data(), 2, 3, buffer.data(), 12, 2);
  for (int x = 0; x < 8; ++x) {
    REQUIRE(buffer[x] == image[x]);
    REQUIRE(buffer[12 + x] == image[8 + x]);
  }
  // Fim de cada linha e depois do buffer intactos.
  REQUIRE(buffer[8] == 0xEE);
  REQUIRE(buffer[20] == 0xEE);
  REQUIRE(buffer[24] == 0xEE);
}

TEST_CASE("XamReadTileToTexture: stride menor que a linha corta", "[tile]") {
  std::vector<uint8_t> image(4 * 1 * 4, 0x11);
  std::vector<uint8_t> buffer(8 + 4, 0xEE);
  CopyTileRows(image.data(), 4, 1, buffer.data(), 8, 1);
  for (int x = 0; x < 8; ++x) REQUIRE(buffer[x] == 0x11);
  REQUIRE(buffer[8] == 0xEE);
}

}  // namespace
