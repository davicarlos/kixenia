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
#include <string>
#include <vector>

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/xboxkrnl/xecrypt_rotsum.h"

namespace {

using namespace xe::kernel::xboxkrnl;

std::vector<uint8_t> Bytes(size_t from, size_t to) {
  std::vector<uint8_t> v;
  for (size_t i = from; i < to; ++i) v.push_back(uint8_t(i));
  return v;
}

std::string Hex(const std::vector<uint8_t>& v) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (uint8_t b : v) {
    s += d[b >> 4];
    s += d[b & 15];
  }
  return s;
}

std::string Sha(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b,
                uint32_t out_len = 20) {
  std::vector<uint8_t> out(out_len, 0);
  XeCryptRotSumSha(a.data(), uint32_t(a.size()), b.data(), uint32_t(b.size()),
                   out.data(), out_len);
  return Hex(out);
}

TEST_CASE("The accumulators follow the kernel's loop", "[crypt]") {
  // One qword, 1: s1 = rotl(1, 29), and the subtraction and the flag take s2 and
  // s3 to all ones (worked from the instructions at 0x1CE0 of the 4BL).
  uint64_t s[4] = {0, 0, 0, 0};
  const uint8_t one[8] = {0, 0, 0, 0, 0, 0, 0, 1};
  RotSumAccumulate(s, one, 8);
  REQUIRE(s[0] == 0);
  REQUIRE(s[1] == 0x20000000ull);
  REQUIRE(s[2] == ~0ull);
  REQUIRE(s[3] == ~0ull);
}

TEST_CASE("The accumulators take whole qwords only", "[crypt]") {
  uint64_t a[4] = {0, 0, 0, 0}, b[4] = {0, 0, 0, 0};
  const auto data = Bytes(0, 20);
  RotSumAccumulate(a, data.data(), 20);  // two qwords
  RotSumAccumulate(b, data.data(), 16);
  for (int i = 0; i < 4; ++i) REQUIRE(a[i] == b[i]);
}

TEST_CASE("XeCryptRotSumSha gives the digest of the kernel's algorithm",
          "[crypt]") {
  // Vectors from a port of the accumulator and the SHA order that reproduced
  // the integrity hash of a real boot image.
  REQUIRE(Sha(Bytes(0, 16), Bytes(16, 48)) ==
          "2ff273ae5d1c94c080de84f41822faf3a852b49d");
  REQUIRE(Sha({}, {}) == "c1f48a59c2629f48b955483785512db79040b3c1");
  // Lengths that aren't a multiple of 8: the SHA covers all the bytes.
  REQUIRE(Sha(Bytes(0, 13), Bytes(13, 30)) ==
          "0fe1f820dbf57d92eec721de2414d56f247f8825");
  REQUIRE(Sha(Bytes(0, 40), Bytes(40, 104)) ==
          "07094c5e5c37bba4b92e5bccfccaf5932b63aad5");
}

TEST_CASE("XeCryptRotSumSha gives only as many bytes as asked", "[crypt]") {
  REQUIRE(Sha(Bytes(0, 16), Bytes(16, 48), 10) == "2ff273ae5d1c94c080de");
  // More than 20 is 20.
  REQUIRE(Sha(Bytes(0, 16), Bytes(16, 48), 32).substr(0, 40) ==
          "2ff273ae5d1c94c080de84f41822faf3a852b49d");
  std::vector<uint8_t> untouched(4, 0xEE);
  XeCryptRotSumSha(nullptr, 0, nullptr, 0, untouched.data(), 0);
  REQUIRE(untouched[0] == 0xEE);
}

}  // namespace
