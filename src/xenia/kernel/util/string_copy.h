/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_STRING_COPY_H_
#define XENIA_KERNEL_UTIL_STRING_COPY_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace xe {
namespace kernel {
namespace util {

// Where RtlUnicodeStringToAnsiString puts a converted string into a buffer of
// |capacity| bytes that the guest gave (the destination's maximum length). The
// buffer capacity - 1 was computed in 32 bits, so a capacity of 0 gave a copy
// of 0xFFFFFFFF bytes and a write at index -1.
struct AnsiCopyPlan {
  // Bytes to copy from the converted string, with its terminator when it fits.
  size_t copy_bytes;
  // Index where a terminator is written, or SIZE_MAX when none is.
  size_t terminator_index;
  // The length to give the destination: the characters, not the terminator.
  size_t length;
  // The string did not fit.
  bool overflow;
};

inline AnsiCopyPlan PlanAnsiCopy(size_t ansi_size, size_t capacity) {
  if (capacity == 0) {
    return {0, SIZE_MAX, 0, true};
  }
  if (capacity < ansi_size + 1) {
    return {capacity - 1, capacity - 1, capacity - 1, true};
  }
  return {ansi_size + 1, SIZE_MAX, ansi_size, false};
}

// What RtlUnicodeStringToAnsiString makes of the characters, as the 1888 kernel
// does it (0x8006D148): a byte per character, the character itself under 256
// and '?' above, not UTF-8 (which gave two or three bytes for one character).
inline std::string UnicodeToAnsiBytes(std::u16string_view source) {
  std::string ansi;
  ansi.reserve(source.size());
  for (char16_t c : source) {
    ansi.push_back(c < 256 ? static_cast<char>(c) : '?');
  }
  return ansi;
}

// How many bytes RtlCopyUnicodeString copies. Both lengths of a UNICODE_STRING
// are in bytes, and the copy used to be twice this.
inline size_t UnicodeCopyBytes(uint16_t destination_maximum_length,
                               uint16_t source_length) {
  return std::min(destination_maximum_length, source_length);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_STRING_COPY_H_
