/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <string>

#include "xenia/kernel/util/avatar_asset_enum.h"

namespace {

using namespace xe::kernel::util::avatar_asset_enum;

constexpr uint32_t kGuest = 0x40000000;

uint32_t Be32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 |
         p[3];
}

void PutBe32(std::vector<uint8_t>& v, size_t at, uint32_t x) {
  v[at] = uint8_t(x >> 24);
  v[at + 1] = uint8_t(x >> 16);
  v[at + 2] = uint8_t(x >> 8);
  v[at + 3] = uint8_t(x);
}

void PutString(std::vector<uint8_t>& v, const std::u16string& s) {
  for (char16_t c : s) {
    v.push_back(uint8_t(c >> 8));
    v.push_back(uint8_t(c));
  }
  v.push_back(0);
  v.push_back(0);
}

// A section 6 entry as GpdInfoTitle::AddAvatarAward writes it, with strings.
std::vector<uint8_t> Entry(uint8_t index, uint32_t flags, std::u16string name,
                           std::u16string desc, std::u16string locked) {
  std::vector<uint8_t> e(44, 0);
  PutBe32(e, 0, 44);
  e[4] = 0xAA;   // asset id
  e[8] = 0x00;   // award index, big-endian, at asset id 4..5
  e[9] = index;
  e[11] = 1;     // body
  PutBe32(e, 16, 0x4D5308ED);
  PutBe32(e, 20, 0x100 + index);  // image id
  PutBe32(e, 24, flags);
  PutBe32(e, 28, 0x01D00000);  // time
  PutBe32(e, 32, 0x12345678);
  PutBe32(e, 36, 0x77);
  PutString(e, name);
  PutString(e, desc);
  PutString(e, locked);
  return e;
}

std::u16string ReadString(const std::vector<uint8_t>& buf, uint32_t ptr) {
  std::u16string s;
  for (size_t at = ptr - kGuest; buf[at] || buf[at + 1]; at += 2) {
    s.push_back(char16_t(buf[at] << 8 | buf[at + 1]));
  }
  return s;
}

TEST_CASE("Avatar assets: buffer size per item", "[avatarassetenum]") {
  REQUIRE(BufferSize(10, 0) == 520);
  REQUIRE(BufferSize(10, 1) == 5160);
  REQUIRE(BufferSize(3, 7) == 3 * 516);
  REQUIRE(BufferSize(3, 8) == 3 * 52);
}

TEST_CASE("Avatar assets: walk order", "[avatarassetenum]") {
  const std::vector<uint64_t> stored = {1, 2, 3};
  REQUIRE(WalkOrder({}, stored) == std::vector<uint64_t>{3, 2, 1});
  // A sync list {id, sync id}: walked from its last item; ids missing from
  // it come first.
  std::vector<uint8_t> list(32, 0);
  list[7] = 3;
  list[15] = 9;
  list[23] = 1;
  list[31] = 10;
  REQUIRE(WalkOrder(list, stored) == std::vector<uint64_t>{2, 1, 3});
}

TEST_CASE("Avatar assets: records without strings", "[avatarassetenum]") {
  std::vector<std::vector<uint8_t>> entries = {
      Entry(2, 0x120000, u"B", u"b", u"lb"),
      Entry(1, 0x130000, u"A", u"a", u"la")};
  std::vector<uint8_t> buf(2 * 52, 0xCC);
  auto r = WriteRecords(buf.data(), kGuest, uint32_t(buf.size()), 2, 0, 0,
                        entries);
  REQUIRE(r.status == kSuccess);
  REQUIRE(r.written == 2);
  REQUIRE(r.consumed == 2);
  const uint8_t* a = buf.data();
  REQUIRE(Be32(a + 0) == 2);           // award id from asset id 4..5
  REQUIRE(a[4] == 0xAA);               // asset id
  REQUIRE(Be32(a + 20) == 0);          // no strings asked
  REQUIRE(Be32(a + 32) == 0x102);      // image id
  REQUIRE(Be32(a + 36) == 0);          // no 0x10000: no time
  REQUIRE(Be32(a + 44) == 0x120000);
  REQUIRE(Be32(a + 48) == 0x77);
  const uint8_t* b = buf.data() + 52;
  REQUIRE(Be32(b + 0) == 1);
  REQUIRE(Be32(b + 36) == 0x01D00000);  // 0x10000: the time is kept
  REQUIRE(Be32(b + 40) == 0x12345678);
}

TEST_CASE("Avatar assets: strings after the records", "[avatarassetenum]") {
  std::vector<std::vector<uint8_t>> entries = {
      Entry(1, 0, u"Glasses", u"Earned", u"Locked")};
  std::vector<uint8_t> buf(BufferSize(1, 5), 0);
  // Only the name and the unearned description; the cursor still moves
  // past the earned one.
  auto r = WriteRecords(buf.data(), kGuest, uint32_t(buf.size()), 1, 5, 0,
                        entries);
  REQUIRE(r.status == kSuccess);
  REQUIRE(Be32(buf.data() + 20) == kGuest + 52);
  REQUIRE(ReadString(buf, Be32(buf.data() + 20)) == u"Glasses");
  REQUIRE(Be32(buf.data() + 24) == 0);
  REQUIRE(Be32(buf.data() + 28) == kGuest + 52 + 16);
  REQUIRE(ReadString(buf, Be32(buf.data() + 28)) == u"Locked");
}

TEST_CASE("Avatar assets: start index, missing entries and the end",
          "[avatarassetenum]") {
  std::vector<std::vector<uint8_t>> entries = {
      Entry(3, 0, u"C", u"", u""), {}, Entry(1, 0, u"A", u"", u"")};
  std::vector<uint8_t> buf(52, 0);
  auto r = WriteRecords(buf.data(), kGuest, 52, 1, 0, 0, entries);
  REQUIRE(r.written == 1);
  REQUIRE(r.consumed == 1);
  REQUIRE(Be32(buf.data()) == 3);
  // From 1: the missing entry counts as failed and is passed over.
  r = WriteRecords(buf.data(), kGuest, 52, 1, 0, 1, entries);
  REQUIRE(r.written == 1);
  REQUIRE(r.consumed == 2);
  REQUIRE(Be32(buf.data()) == 1);
  r = WriteRecords(buf.data(), kGuest, 52, 1, 0, 3, entries);
  REQUIRE(r.status == kNoMoreFiles);
  REQUIRE(r.written == 0);
  REQUIRE(r.consumed == 0);
}

TEST_CASE("Avatar assets: a short buffer fails the whole call",
          "[avatarassetenum]") {
  std::vector<std::vector<uint8_t>> entries = {Entry(1, 0, u"A", u"", u""),
                                               Entry(2, 0, u"B", u"", u"")};
  std::vector<uint8_t> buf(1024, 0);
  // Under cItem records.
  auto r = WriteRecords(buf.data(), kGuest, 103, 2, 0, 0, entries);
  REQUIRE(r.status == kInsufficientBuffer);
  // Room for the records but strings for one item only: nothing returned.
  r = WriteRecords(buf.data(), kGuest, 2 * 52 + 464, 2, 1, 0, entries);
  REQUIRE(r.status == kInsufficientBuffer);
  REQUIRE(r.written == 0);
  REQUIRE(r.consumed == 0);
  // An entry over 508 bytes.
  std::vector<std::vector<uint8_t>> big = {std::vector<uint8_t>(509, 0)};
  r = WriteRecords(buf.data(), kGuest, 52, 1, 0, 0, big);
  REQUIRE(r.status == kInsufficientBuffer);
}

}  // namespace
