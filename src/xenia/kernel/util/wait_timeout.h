/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_WAIT_TIMEOUT_H_
#define XENIA_KERNEL_UTIL_WAIT_TIMEOUT_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// The longest wait in milliseconds; a host wait this long is unbounded in
// practice (about 49 days).
constexpr uint32_t kWaitTimeoutMaxMs = 0xFFFFFFFF;

// The interval of KeWaitFor*, KeDelayExecutionThread and the Nt waits, in
// 100 ns ticks: negative is relative to now, positive is an absolute
// FILETIME, 0 only polls. A relative 0x8000000000000000 is what xam passes
// for INFINITE (RtlSleep, 0x81721BC0). `now` is the guest system time.
// Absolute times round up so the wait does not end early.
inline uint32_t WaitTimeoutToMs(int64_t ticks, uint64_t now) {
  uint64_t ms;
  if (ticks > 0) {
    const uint64_t due = static_cast<uint64_t>(ticks);
    if (due <= now) {
      return 0;
    }
    ms = (due - now + 9999) / 10000;
  } else if (ticks < 0) {
    const uint64_t length = uint64_t{0} - static_cast<uint64_t>(ticks);
    ms = length / 10000;
  } else {
    return 0;
  }
  return ms >= kWaitTimeoutMaxMs ? kWaitTimeoutMaxMs
                                 : static_cast<uint32_t>(ms);
}

// A Win32 timeout in milliseconds as an NT interval, as XapiFormatTimeOut
// (0x81722DA0) does: INFINITE has no interval, anything else is relative.
constexpr int64_t MillisecondsToWaitTicks(uint32_t ms) {
  return -10000 * static_cast<int64_t>(ms);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_WAIT_TIMEOUT_H_
