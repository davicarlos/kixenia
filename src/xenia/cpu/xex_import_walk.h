/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_CPU_XEX_IMPORT_WALK_H_
#define XENIA_CPU_XEX_IMPORT_WALK_H_

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace xe {
namespace cpu {

// Reading the import libraries of an XEX out of its optional header (the
// import libraries header, with its size at +0, then the string table's size
// at +4 and count at +8, the strings from +0xC, then the libraries). Every
// number here is the file's: the loader had the names in an array of 32 on the
// stack, filled up to the count of the file (a count over 32 wrote past the
// array), read each string to a terminator it never checked was there, and
// stepped over the libraries by their own size without comparing any of it to
// the size of the header. Those were only asserts, which are gone from a
// release build.

constexpr size_t kMaxImportLibraryNames = 32;
constexpr uint32_t kImportLibraryHeaderSize = 0x28;

namespace import_walk_detail {
inline uint32_t Be32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
inline uint16_t Be16(const uint8_t* p) {
  return static_cast<uint16_t>((uint32_t(p[0]) << 8) | uint32_t(p[1]));
}
}  // namespace import_walk_detail

struct ImportStringTable {
  std::string_view names[kMaxImportLibraryNames];  // Empty when not read.
  uint32_t count = 0;                              // As the file says.
  // Where the libraries start: the end of the string table.
  uint32_t libraries_offset = 0;
};

// |data| is the optional header and |size| its size (the field at +0).
// Fails when the string table doesn't fit in the header, has more names than
// the loader holds, or has a name that doesn't end inside it.
inline bool ParseImportStringTable(const uint8_t* data, size_t size,
                                   ImportStringTable* out) {
  if (size < 12) {
    return false;
  }
  const uint32_t table_size = import_walk_detail::Be32(data + 4);
  const uint32_t count = import_walk_detail::Be32(data + 8);
  // In 64 bits: table_size + 12 can wrap around 32.
  if (uint64_t(table_size) + 12 > size || count > kMaxImportLibraryNames) {
    return false;
  }
  const char* strings = reinterpret_cast<const char*>(data + 12);
  uint64_t i = 0;
  for (uint32_t o = 0; i < table_size && o < count; ++o) {
    size_t length = 0;
    while (i + length < table_size && strings[i + length] != '\0') {
      ++length;
    }
    if (i + length >= table_size) {
      return false;  // No terminator inside the table.
    }
    out->names[o] = std::string_view(strings + i, length);
    i += length + 1;
    // Padding
    if ((i % 4) != 0) {
      i += 4 - (i % 4);
    }
  }
  out->count = count;
  out->libraries_offset = table_size + 12;
  return true;
}

struct ImportLibraryRef {
  uint32_t size = 0;
  uint16_t name_index = 0;
  uint16_t count = 0;
};

enum class ImportLibraryStatus {
  kEnd,        // No more libraries.
  kOk,
  kMalformed,  // Not inside the header, or not consistent.
};

// Reads the library at |offset| in a header of |size| bytes. A library of size
// 0 ends the list, as before.
inline ImportLibraryStatus ReadImportLibrary(const uint8_t* data, size_t size,
                                             uint32_t offset,
                                             ImportLibraryRef* out) {
  if (offset >= size) {
    return ImportLibraryStatus::kEnd;
  }
  if (uint64_t(offset) + kImportLibraryHeaderSize > size) {
    return ImportLibraryStatus::kMalformed;
  }
  const uint8_t* p = data + offset;
  const uint32_t library_size = import_walk_detail::Be32(p);
  if (library_size == 0) {
    return ImportLibraryStatus::kEnd;
  }
  const uint16_t name_index = import_walk_detail::Be16(p + 0x24);
  const uint16_t count = import_walk_detail::Be16(p + 0x26);
  if (library_size < kImportLibraryHeaderSize ||
      uint64_t(offset) + library_size > size ||
      uint64_t(kImportLibraryHeaderSize) + uint64_t(count) * 4 >
          library_size) {
    return ImportLibraryStatus::kMalformed;
  }
  out->size = library_size;
  out->name_index = name_index;
  out->count = count;
  return ImportLibraryStatus::kOk;
}

}  // namespace cpu
}  // namespace xe

#endif  // XENIA_CPU_XEX_IMPORT_WALK_H_
