/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_SNPRINTF_RESULT_H_
#define XENIA_KERNEL_UTIL_SNPRINTF_RESULT_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

struct SnprintfPlan {
  uint32_t copy;    // characters to copy into the buffer
  bool terminate;   // write a terminator after them
  int32_t result;   // what the call returns
};

// The kernel's _vsnprintf/_vsnwprintf (17559, char output at 0x8010E2A8):
// a NULL buffer with a count of 0 only counts, returning the length the
// output needs. Output that fits is copied, with a terminator when there is
// room for one; output longer than the buffer is cut at its size without a
// terminator and the call returns -1. `length` is the formatted length, or
// negative on a format error.
constexpr SnprintfPlan PlanSnprintf(int32_t length, bool has_buffer,
                                    uint32_t buffer_count) {
  if (length < 0) {
    return {0, has_buffer && buffer_count > 0, -1};
  }
  if (!has_buffer) {
    return {0, false, buffer_count == 0 ? length : -1};
  }
  const uint32_t needed = static_cast<uint32_t>(length);
  if (needed <= buffer_count) {
    return {needed, needed < buffer_count, length};
  }
  return {buffer_count, false, -1};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SNPRINTF_RESULT_H_
