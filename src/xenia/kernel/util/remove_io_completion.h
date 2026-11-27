/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_REMOVE_IO_COMPLETION_H_
#define XENIA_KERNEL_UTIL_REMOVE_IO_COMPLETION_H_

#include <cstdint>
#include <limits>

namespace xe {
namespace kernel {
namespace util {

// Kernel 17559, NtRemoveIoCompletion (0x8006BD40) passes the title's
// LARGE_INTEGER to KeRemoveQueue as it is: all 64 bits, so a relative wait
// stays negative. Without a timeout the wait has no end.
inline int64_t RemoveIoCompletionWaitTicks(const int64_t* timeout) {
  return timeout ? *timeout : std::numeric_limits<int64_t>::min();
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_REMOVE_IO_COMPLETION_H_
