/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_MESSAGE_BOX_ARGS_H_
#define XENIA_KERNEL_UTIL_MESSAGE_BOX_ARGS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// xam 17559, XamShowMessageBoxUI (0x816C5538..0x816C55FC): the checks that
// return ERROR_INVALID_PARAMETER (87) before any dialog shows, also writing
// it to the overlapped's extended error.
// - the user is 0xFF or below 4;
// - no flag in 0xFFC00EF8;
// - 1 to 3 buttons with the focus on one of them, or no buttons with one of
//   the 0x370000 modes;
// - 0x100000 and 0x200000 not both; 0x100000 needs a button and the focus on
//   the first; 0x200000 needs two buttons and the focus past the first;
// - a result to write to.
constexpr bool MessageBoxArgsValid(uint32_t user_index, uint32_t button_count,
                                   uint32_t active_button, uint32_t flags,
                                   bool has_result) {
  if (user_index != 0xFF && user_index >= 4) {
    return false;
  }
  if (flags & 0xFFC00EF8) {
    return false;
  }
  const bool focus_ok = button_count >= 1 && button_count <= 3 &&
                        active_button < button_count;
  if (!focus_ok) {
    if (button_count != 0 || !(flags & 0x370000)) {
      return false;
    }
  }
  const bool first_mode = (flags & 0x100000) != 0;
  const bool second_mode = (flags & 0x200000) != 0;
  if (first_mode && second_mode) {
    return false;
  }
  if (first_mode && (button_count < 1 || active_button != 0)) {
    return false;
  }
  if (second_mode && (button_count < 2 || active_button < 1)) {
    return false;
  }
  return has_result;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_MESSAGE_BOX_ARGS_H_
