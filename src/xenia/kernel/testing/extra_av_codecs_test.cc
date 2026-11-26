/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/extra_av_codecs.h"

namespace {

using namespace xe::kernel::util;

constexpr uint32_t kNotFound = 0x80070490;

TEST_CASE("XamLoadExtraAVCodecs: saida nula devolve E_POINTER", "[codecs]") {
  ExtraAVCodecsState s;
  int loads = 0;
  auto r = LoadExtraAVCodecs(
      s, nullptr, [&](uint32_t*) { return ++loads, 0u; },
      [](uint32_t, uint32_t*) { return 0u; }, [](uint32_t) {});
  REQUIRE(r == 0x80004003);
  REQUIRE(loads == 0);
}

TEST_CASE("XamLoadExtraAVCodecs: sem o XEX no cache zera a saida",
          "[codecs]") {
  ExtraAVCodecsState s;
  uint32_t out = 0xDEADBEEF;
  auto r = LoadExtraAVCodecs(
      s, &out, [](uint32_t*) { return kNotFound; },
      [](uint32_t, uint32_t*) { return 0u; }, [](uint32_t) {});
  REQUIRE(r == kNotFound);
  REQUIRE(out == 0);
  REQUIRE(s.refcount == 0);
}

TEST_CASE("XamLoadExtraAVCodecs: export ausente descarrega o modulo",
          "[codecs]") {
  ExtraAVCodecsState s;
  uint32_t out = 1;
  uint32_t unloaded = 0;
  auto r = LoadExtraAVCodecs(
      s, &out,
      [](uint32_t* m) {
        *m = 0x1234;
        return 0u;
      },
      [](uint32_t, uint32_t*) { return 0xC0000139u; },
      [&](uint32_t m) { unloaded = m; });
  REQUIRE(r == 0xD0000139);
  REQUIRE(out == 0);
  REQUIRE(unloaded == 0x1234);
  REQUIRE(s.module == 0);
  REQUIRE(s.refcount == 0);
}

TEST_CASE("XamLoadExtraAVCodecs: carga conta referencias", "[codecs]") {
  ExtraAVCodecsState s;
  int loads = 0;
  uint32_t unloaded = 0;
  auto load = [&](uint32_t* m) {
    ++loads;
    *m = 0x1234;
    return 0u;
  };
  auto resolve = [](uint32_t, uint32_t* p) {
    *p = 0x82001000;
    return 0u;
  };
  auto unload = [&](uint32_t m) { unloaded = m; };
  uint32_t a = 0, b = 0;
  REQUIRE(LoadExtraAVCodecs(s, &a, load, resolve, unload) == 0);
  REQUIRE(LoadExtraAVCodecs(s, &b, load, resolve, unload) == 0);
  REQUIRE(loads == 1);
  REQUIRE(a == 0x82001000);
  REQUIRE(b == 0x82001000);
  REQUIRE(s.refcount == 2);

  UnloadExtraAVCodecs(s, unload);
  REQUIRE(unloaded == 0);
  UnloadExtraAVCodecs(s, unload);
  REQUIRE(unloaded == 0x1234);
  REQUIRE(s.module == 0);
  REQUIRE(s.proc == 0);
  UnloadExtraAVCodecs(s, unload);
  REQUIRE(s.refcount == 0);
}

}  // namespace
