/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/unicode_downcase.h"

namespace {

using xe::kernel::util::DowncaseUnicodeChar;
using xe::kernel::util::UpcaseUnicodeChar;

TEST_CASE("RtlDowncaseUnicodeChar: tabela do kernel 17559", "[downcase]") {
  REQUIRE(DowncaseUnicodeChar(0x41) == 0x61);
  REQUIRE(DowncaseUnicodeChar(0x7A) == 0x7A);
  REQUIRE(DowncaseUnicodeChar(0xC9) == 0xE9);    // É
  REQUIRE(DowncaseUnicodeChar(0xD0) == 0xF0);    // Ð
  REQUIRE(DowncaseUnicodeChar(0x391) == 0x3B1);  // Α grego
  REQUIRE(DowncaseUnicodeChar(0x410) == 0x430);  // А cirílico
  REQUIRE(DowncaseUnicodeChar(0xFF21) == 0xFF41);  // Ａ largura total
  REQUIRE(DowncaseUnicodeChar(0x130) == 0x130);  // İ fica igual no 17559
  REQUIRE(DowncaseUnicodeChar(0xE9) == 0xE9);
}

TEST_CASE("RtlDowncaseUnicodeChar: 673 caracteres mudam", "[downcase]") {
  int changed = 0;
  for (uint32_t c = 0; c < 0x10000; ++c) {
    if (DowncaseUnicodeChar(static_cast<uint16_t>(c)) != c) {
      ++changed;
    }
  }
  REQUIRE(changed == 673);
}

TEST_CASE("RtlUpcaseUnicodeChar: tabela do kernel 17559", "[downcase]") {
  REQUIRE(UpcaseUnicodeChar(0x61) == 0x41);
  REQUIRE(UpcaseUnicodeChar(0x41) == 0x41);
  REQUIRE(UpcaseUnicodeChar(0xE9) == 0xC9);      // é
  REQUIRE(UpcaseUnicodeChar(0xFF) == 0x178);     // ÿ
  REQUIRE(UpcaseUnicodeChar(0x3B1) == 0x391);    // α
  REQUIRE(UpcaseUnicodeChar(0x430) == 0x410);    // а
  REQUIRE(UpcaseUnicodeChar(0xFF41) == 0xFF21);  // ａ
  int changed = 0;
  for (uint32_t c = 0; c < 0x10000; ++c) {
    if (UpcaseUnicodeChar(static_cast<uint16_t>(c)) != c) {
      ++changed;
    }
  }
  REQUIRE(changed == 636);
}

}  // namespace
