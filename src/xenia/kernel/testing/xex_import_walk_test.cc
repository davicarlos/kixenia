/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "third_party/catch/include/catch.hpp"

#include "xenia/cpu/xex_import_walk.h"

namespace {

using xe::cpu::ImportLibraryRef;
using xe::cpu::ImportLibraryStatus;
using xe::cpu::ImportStringTable;
using xe::cpu::ParseImportStringTable;
using xe::cpu::ReadImportLibrary;

void PutBe32(std::vector<uint8_t>& v, size_t at, uint32_t x) {
  v[at] = uint8_t(x >> 24);
  v[at + 1] = uint8_t(x >> 16);
  v[at + 2] = uint8_t(x >> 8);
  v[at + 3] = uint8_t(x);
}
void PutBe16(std::vector<uint8_t>& v, size_t at, uint16_t x) {
  v[at] = uint8_t(x >> 8);
  v[at + 1] = uint8_t(x);
}

// A header with the given strings (each padded to 4), then |libs| libraries
// of the given sizes and name indexes.
struct Built {
  std::vector<uint8_t> data;
  uint32_t libraries_offset;
};
Built Build(const std::vector<std::string>& names) {
  std::vector<uint8_t> strings;
  for (const auto& n : names) {
    strings.insert(strings.end(), n.begin(), n.end());
    strings.push_back(0);
    while (strings.size() % 4) strings.push_back(0);
  }
  Built b;
  b.data.resize(12 + strings.size());
  PutBe32(b.data, 4, uint32_t(strings.size()));
  PutBe32(b.data, 8, uint32_t(names.size()));
  std::memcpy(b.data.data() + 12, strings.data(), strings.size());
  b.libraries_offset = uint32_t(b.data.size());
  return b;
}
void AddLibrary(Built& b, uint16_t name_index, uint16_t count,
                uint32_t declared_size = 0) {
  const size_t at = b.data.size();
  const uint32_t size = 0x28 + count * 4;
  b.data.resize(at + size);
  PutBe32(b.data, at, declared_size ? declared_size : size);
  PutBe16(b.data, at + 0x24, name_index);
  PutBe16(b.data, at + 0x26, count);
}
void Seal(Built& b) { PutBe32(b.data, 0, uint32_t(b.data.size())); }

TEST_CASE("ParseImportStringTable reads a valid table", "[xex]") {
  auto b = Build({"xboxkrnl.exe", "xam.xex"});
  Seal(b);
  ImportStringTable table;
  REQUIRE(ParseImportStringTable(b.data.data(), b.data.size(), &table));
  REQUIRE(table.count == 2);
  REQUIRE(table.names[0] == "xboxkrnl.exe");
  REQUIRE(table.names[1] == "xam.xex");
  REQUIRE(table.libraries_offset == b.libraries_offset);
}

TEST_CASE("ParseImportStringTable refuses more names than it holds", "[xex]") {
  // 33 names: the loader wrote the 33rd past its array of 32 on the stack.
  std::vector<std::string> names(33, "a");
  auto b = Build(names);
  Seal(b);
  ImportStringTable table;
  REQUIRE_FALSE(ParseImportStringTable(b.data.data(), b.data.size(), &table));
}

TEST_CASE("ParseImportStringTable refuses a name with no terminator", "[xex]") {
  auto b = Build({"abc"});
  Seal(b);
  // Overwrite the terminator and padding with letters.
  for (size_t i = 12; i < b.data.size(); ++i) b.data[i] = 'x';
  ImportStringTable table;
  REQUIRE_FALSE(ParseImportStringTable(b.data.data(), b.data.size(), &table));
}

TEST_CASE("ParseImportStringTable refuses a table that doesn't fit", "[xex]") {
  auto b = Build({"abc"});
  Seal(b);
  ImportStringTable table;
  // table size over the header size.
  PutBe32(b.data, 4, 0x1000);
  REQUIRE_FALSE(ParseImportStringTable(b.data.data(), b.data.size(), &table));
  // table size + 12 wraps around 32 bits.
  PutBe32(b.data, 4, 0xFFFFFFF8u);
  REQUIRE_FALSE(ParseImportStringTable(b.data.data(), b.data.size(), &table));
  REQUIRE_FALSE(ParseImportStringTable(b.data.data(), 8, &table));
}

TEST_CASE("ReadImportLibrary walks valid libraries", "[xex]") {
  auto b = Build({"xboxkrnl.exe", "xam.xex"});
  AddLibrary(b, 0, 3);
  AddLibrary(b, 1, 0);
  Seal(b);
  uint32_t offset = b.libraries_offset;
  ImportLibraryRef lib;
  REQUIRE(ReadImportLibrary(b.data.data(), b.data.size(), offset, &lib) ==
          ImportLibraryStatus::kOk);
  REQUIRE(lib.name_index == 0);
  REQUIRE(lib.count == 3);
  REQUIRE(lib.size == 0x28 + 12);
  offset += lib.size;
  REQUIRE(ReadImportLibrary(b.data.data(), b.data.size(), offset, &lib) ==
          ImportLibraryStatus::kOk);
  REQUIRE(lib.name_index == 1);
  offset += lib.size;
  REQUIRE(ReadImportLibrary(b.data.data(), b.data.size(), offset, &lib) ==
          ImportLibraryStatus::kEnd);
}

TEST_CASE("ReadImportLibrary refuses libraries that don't fit", "[xex]") {
  ImportLibraryRef lib;
  {
    // Size under the header of a library.
    auto b = Build({"a"});
    AddLibrary(b, 0, 0, 0x10);
    Seal(b);
    REQUIRE(ReadImportLibrary(b.data.data(), b.data.size(), b.libraries_offset,
                              &lib) == ImportLibraryStatus::kMalformed);
  }
  {
    // Size past the header.
    auto b = Build({"a"});
    AddLibrary(b, 0, 0, 0x10000);
    Seal(b);
    REQUIRE(ReadImportLibrary(b.data.data(), b.data.size(), b.libraries_offset,
                              &lib) == ImportLibraryStatus::kMalformed);
  }
  {
    // A count whose table is longer than the library.
    auto b = Build({"a"});
    AddLibrary(b, 0, 0);
    PutBe16(b.data, b.libraries_offset + 0x26, 0xFFFF);
    Seal(b);
    REQUIRE(ReadImportLibrary(b.data.data(), b.data.size(), b.libraries_offset,
                              &lib) == ImportLibraryStatus::kMalformed);
  }
  {
    // Starts but its header doesn't fit.
    auto b = Build({"a"});
    b.data.resize(b.data.size() + 8);
    PutBe32(b.data, b.libraries_offset, 8);
    Seal(b);
    REQUIRE(ReadImportLibrary(b.data.data(), b.data.size(), b.libraries_offset,
                              &lib) == ImportLibraryStatus::kMalformed);
  }
}

}  // namespace
