/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_MEMORY_COMPARE_H_
#define XENIA_KERNEL_UTIL_MEMORY_COMPARE_H_

#include <cstddef>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// What RtlCompareMemory returns: the number of bytes, from the start, that
// match before the first one that differs, or the length when none does. It
// used to count every equal byte in the range, so "abcd" against "abXd" gave 3
// where the answer is 2.
inline size_t CompareMemoryPrefix(const uint8_t* first, const uint8_t* second,
                                  size_t length) {
  size_t matching = 0;
  while (matching < length && first[matching] == second[matching]) {
    ++matching;
  }
  return matching;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_MEMORY_COMPARE_H_
