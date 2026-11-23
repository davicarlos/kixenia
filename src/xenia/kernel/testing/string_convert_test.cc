/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/util/string_convert.h"

#include "third_party/catch/include/catch.hpp"

namespace xe {
namespace kernel {
namespace util {

TEST_CASE("MultiByteToUnicodeN: tamanho do destino ímpar e truncamento",
          "[string_convert]") {
  const uint8_t src[4] = {'a', 'b', 'c', 'd'};
  uint16_t dest[4] = {0xEEEE, 0xEEEE, 0xEEEE, 0xEEEE};
  REQUIRE(MultiByteToUnicodeN(src, 4, 5, dest) == 2);
  REQUIRE(dest[0] == 'a');
  REQUIRE(dest[1] == 'b');
  REQUIRE(dest[2] == 0xEEEE);  // sem escrita além, sem terminador
}

TEST_CASE("MultiByteToUnicodeN: origem menor, vazia e sem sinal",
          "[string_convert]") {
  const uint8_t src[3] = {0x80, 0xFF, 0x00};
  uint16_t dest[8] = {};
  REQUIRE(MultiByteToUnicodeN(src, 3, 16, dest) == 3);
  REQUIRE(dest[0] == 0x0080);
  REQUIRE(dest[1] == 0x00FF);
  REQUIRE(dest[2] == 0x0000);
  REQUIRE(MultiByteToUnicodeN(src, 0, 16, dest) == 0);
}

TEST_CASE("UnicodeToMultiByteN: troca por '?', sem terminador",
          "[string_convert]") {
  const uint16_t src[3] = {0x00FF, 0x0100, 'x'};
  uint8_t dest[4] = {0xEE, 0xEE, 0xEE, 0xEE};
  REQUIRE(UnicodeToMultiByteN(src, 6, 4, dest) == 3);
  REQUIRE(dest[0] == 0xFF);
  REQUIRE(dest[1] == '?');
  REQUIRE(dest[2] == 'x');
  REQUIRE(dest[3] == 0xEE);
}

TEST_CASE("UnicodeToMultiByteN: tamanho de origem ímpar e destino curto",
          "[string_convert]") {
  const uint16_t src[2] = {'a', 'b'};
  uint8_t dest[4] = {0xEE, 0xEE, 0xEE, 0xEE};
  REQUIRE(UnicodeToMultiByteN(src, 3, 4, dest) == 1);  // o byte sobrando cai
  REQUIRE(dest[1] == 0xEE);
  REQUIRE(UnicodeToMultiByteN(src, 4, 1, dest) == 1);  // destino curto
}

}  // namespace util
}  // namespace kernel
}  // namespace xe
