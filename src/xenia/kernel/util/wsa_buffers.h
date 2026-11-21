/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_WSA_BUFFERS_H_
#define XENIA_KERNEL_UTIL_WSA_BUFFERS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// The WSABUF array of a WSASend or WSARecv is the title's: a count read as it
// came (WSASendTo takes it up to 4 billion buffers) and lengths summed in 32
// bits (which wrap, and then the copy that follows writes past what was
// reserved for it).

// More buffers than a title has any use for.
constexpr uint32_t kMaxWsaBuffers = 1024;

// The sum of |count| buffer lengths, or false when there are too many buffers,
// none, or the sum doesn't fit in 32 bits. |*total| is left alone on failure.
inline bool SumWsaBufferLengths(const uint32_t* lengths, uint32_t count,
                                uint32_t* total) {
  if (!count || count > kMaxWsaBuffers) {
    return false;
  }
  uint64_t sum = 0;
  for (uint32_t i = 0; i < count; ++i) {
    sum += lengths[i];
  }
  if (sum > UINT32_MAX) {
    return false;
  }
  *total = static_cast<uint32_t>(sum);
  return true;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_WSA_BUFFERS_H_
