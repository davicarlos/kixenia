/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/snprintf_result.h"
#include "xenia/kernel/util/validate_country.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("_vsnprintf: buffer nulo com 0 so conta", "[snprintf]") {
  auto p = PlanSnprintf(12, false, 0);
  REQUIRE(p.result == 12);
  REQUIRE(p.copy == 0);
  REQUIRE_FALSE(p.terminate);
  REQUIRE(PlanSnprintf(12, false, 5).result == -1);
}

TEST_CASE("_vsnprintf: cabe, cabe justo e trunca", "[snprintf]") {
  auto fits = PlanSnprintf(3, true, 10);
  REQUIRE(fits.result == 3);
  REQUIRE(fits.copy == 3);
  REQUIRE(fits.terminate);
  auto exact = PlanSnprintf(10, true, 10);
  REQUIRE(exact.result == 10);
  REQUIRE_FALSE(exact.terminate);
  auto cut = PlanSnprintf(15, true, 10);
  REQUIRE(cut.result == -1);
  REQUIRE(cut.copy == 10);
  REQUIRE_FALSE(cut.terminate);
  REQUIRE(PlanSnprintf(-1, true, 10).result == -1);
}

TEST_CASE("XamGetCountry: pais valido passa", "[country]") {
  auto no_lang = [] { return 0u; };
  REQUIRE(ValidateCountry(13, 0x00FF, no_lang) == 13);
  REQUIRE(ValidateCountry(111, 0x00FF, no_lang) == 111);
}

TEST_CASE("XamGetCountry: fallback por regiao e idioma", "[country]") {
  int asked = 0;
  auto lang = [&](uint32_t l) {
    return [&asked, l] {
      ++asked;
      return l;
    };
  };
  REQUIRE(ValidateCountry(0, 0x00FF, lang(1)) == 103);
  REQUIRE(ValidateCountry(0, 0x0101, lang(1)) == 53);
  REQUIRE(ValidateCountry(112, 0x0102, lang(1)) == 20);
  REQUIRE(ValidateCountry(0, 0x01F8, lang(1)) == 56);
  REQUIRE(ValidateCountry(0, 0x0201, lang(1)) == 6);
  REQUIRE(asked == 0);
  REQUIRE(ValidateCountry(0, 0x02FE, lang(3)) == 24);
  REQUIRE(ValidateCountry(0, 0x02FE, lang(12)) == 88);
  REQUIRE(ValidateCountry(0, 0x02FE, lang(1)) == 35);
  REQUIRE(asked == 3);
}

}  // namespace
