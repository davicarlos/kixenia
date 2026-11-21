/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XHTTP_ARGS_H_
#define XENIA_KERNEL_UTIL_XHTTP_ARGS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// What XHttpOpen takes as arguments, as the xam 17559 checks them
// (0x81769f60). Anything else is NULL with ERROR_INVALID_PARAMETER (0x57). The
// check of the arguments in the emulator set that error and then overwrote it
// with the not supported one, and never looked at the flags.
//
// The access type is 0, 1 or 3 (default, none, named proxy); the proxy bypass
// has to be NULL; and the only flag is 0x10000000, which has to be set: the
// Xbox 360 only does XHTTP asynchronously.
constexpr uint32_t kXHttpFlagAsync = 0x10000000;

inline bool ValidXHttpOpenArgs(uint32_t access_type, bool has_proxy_bypass,
                               uint32_t flags) {
  if (access_type != 0 && access_type != 1 && access_type != 3) {
    return false;
  }
  if (has_proxy_bypass) {
    return false;
  }
  return flags == kXHttpFlagAsync;
}

// Errors of the handle calls. 12018: the handle isn't one of the kind the call
// takes, which is what every handle gets here: Open hands out none.
constexpr uint32_t kXHttpErrorIncorrectHandleType = 0x2EF2;
// ERROR_INVALID_HANDLE, what CloseHandle gives for a handle it doesn't know.
constexpr uint32_t kXHttpErrorInvalidHandle = 6;

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XHTTP_ARGS_H_
