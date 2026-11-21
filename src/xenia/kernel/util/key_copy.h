/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KEY_COPY_H_
#define XENIA_KERNEL_UTIL_KEY_COPY_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// How many bytes of a key to hand to a title that asked for |requested|. The
// length comes from the guest, and XeKeysGetKey copied that many bytes out of
// a static array that holds 12, 16 or 0x110: a title that passed 0x1000 got
// the host memory after the array, and one that passed 0xFFFFFFFF made the host
// read and write up to 4 GiB. The copy is cut to the size of the key.
inline size_t KeyBytesToCopy(size_t key_size, uint32_t requested) {
  return std::min<size_t>(key_size, requested);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KEY_COPY_H_
