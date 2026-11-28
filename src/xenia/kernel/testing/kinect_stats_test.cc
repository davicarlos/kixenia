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

#include "xenia/kernel/util/kinect_stats.h"

namespace {

using namespace xe::kernel::util::kinect_stats;

uint32_t Be32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 |
         p[3];
}

Stats Sample() {
  Stats s;
  s.depth = {101, 102, 103, 104, 105, 106};
  s.color = {201, 202, 203, 204, 205, 206};
  s.out_of_sync = 7;
  s.overflows = 8;
  s.restarts = 9;
  return s;
}

TEST_CASE("Kinect stats: code 8 as 0x8014CF04", "[kinectstats]") {
  std::vector<uint8_t> request(kCode8RequestBytes, 0xEE);
  request[0] = request[1] = request[2] = 0;
  request[3] = 8;
  WriteCode8(Sample(), request.data());
  REQUIRE(Be32(request.data()) == 8);  // the code stays
  REQUIRE(Be32(request.data() + 4) == 0);
  REQUIRE(Be32(request.data() + 32) == 201);
  REQUIRE(Be32(request.data() + 36) == 101);
  REQUIRE(Be32(request.data() + 76) == 7);
  REQUIRE(Be32(request.data() + 80) == 8);
  REQUIRE(Be32(request.data() + 84) == 0);
  REQUIRE(Be32(request.data() + 88) == 9);
  REQUIRE(Be32(request.data() + 96) == 202);
  REQUIRE(Be32(request.data() + 100) == 102);
  REQUIRE(Be32(request.data() + 128) == 203);
  REQUIRE(Be32(request.data() + 132) == 103);
  REQUIRE(Be32(request.data() + 136) == 204);
  REQUIRE(Be32(request.data() + 140) == 104);
  REQUIRE(Be32(request.data() + 144) == 205);
  REQUIRE(Be32(request.data() + 148) == 105);
  REQUIRE(Be32(request.data() + 152) == 206);
  REQUIRE(Be32(request.data() + 156) == 106);
}

TEST_CASE("Kinect stats: the context image from ctx+4900",
          "[kinectstats]") {
  const auto image = ContextImage(Sample());
  REQUIRE(Be32(image.data()) == 0);         // 4900, never written
  REQUIRE(Be32(image.data() + 4) == 101);   // 4904
  REQUIRE(Be32(image.data() + 24) == 106);  // 4924
  REQUIRE(Be32(image.data() + 40) == 0);    // 4940
  REQUIRE(Be32(image.data() + 44) == 201);  // 4944
  REQUIRE(Be32(image.data() + 84) == 7);    // 4984
  REQUIRE(Be32(image.data() + 96) == 9);    // 4996
}

TEST_CASE("Kinect stats: code 37 copies as long as the title asks",
          "[kinectstats]") {
  std::vector<uint8_t> request(kCode37RequestBytes, 0xEE);
  auto put = [&request](size_t at, uint32_t v) {
    request[at] = uint8_t(v >> 24);
    request[at + 1] = uint8_t(v >> 16);
    request[at + 2] = uint8_t(v >> 8);
    request[at + 3] = uint8_t(v);
  };
  put(4, 28);   // depth block up to the ends counter
  put(44, 8);   // color block: its first word and delivered
  put(84, 0);   // nothing
  WriteCode37(ContextImage(Sample()), request.data(), request.size());
  REQUIRE(Be32(request.data() + 4) == 0);
  REQUIRE(Be32(request.data() + 8) == 101);
  REQUIRE(Be32(request.data() + 28) == 106);
  REQUIRE(request[32] == 0xEE);
  REQUIRE(Be32(request.data() + 44) == 0);
  REQUIRE(Be32(request.data() + 48) == 201);
  REQUIRE(request[52] == 0xEE);
  REQUIRE(Be32(request.data() + 84) == 0);
  REQUIRE(request[88] == 0xEE);
}

}  // namespace
