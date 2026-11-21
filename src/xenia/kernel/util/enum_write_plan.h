/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_ENUM_WRITE_PLAN_H_
#define XENIA_KERNEL_UTIL_ENUM_WRITE_PLAN_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// How many items an enumerator may write into the buffer a title gave to
// XamEnumerate. The achievement and title enumerators wrote as many items as
// were asked for (and the achievement one its strings after them) with only an
// assert about the size of the buffer, which is gone from a release build, so a
// small buffer was written past its end in the guest's memory.
struct EnumWritePlan {
  // False when not even one item fits: the call fails with
  // ERROR_INSUFFICIENT_BUFFER.
  bool ok;
  size_t count;
};

inline EnumWritePlan PlanEnumWrite(size_t remaining_items,
                                   size_t items_per_enumerate, size_t item_size,
                                   uint32_t buffer_size) {
  const size_t wanted = std::min(remaining_items, items_per_enumerate);
  if (item_size == 0) {
    return {false, 0};
  }
  const size_t fit = buffer_size / item_size;
  if (fit == 0) {
    return {false, 0};
  }
  return {true, std::min(wanted, fit)};
}

// How many items whose strings, |string_size| bytes each, go from
// |string_offset| in the buffer have them inside it. A size of 0 means no
// strings.
inline size_t ItemsWithStringsInside(uint32_t buffer_size,
                                     size_t string_offset,
                                     size_t string_size) {
  if (string_size == 0) {
    return SIZE_MAX;
  }
  if (buffer_size <= string_offset) {
    return 0;
  }
  return (buffer_size - string_offset) / string_size;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_ENUM_WRITE_PLAN_H_
