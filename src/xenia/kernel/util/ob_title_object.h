/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_OB_TITLE_OBJECT_H_
#define XENIA_KERNEL_UTIL_OB_TITLE_OBJECT_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// ObIsTitleObject (kernel 1888, 0x80071C58): lhz r11,-4(r3);
// rlwinm r3,r11,28,31,31. Devolve o bit 0x10 das flags do cabeçalho do objeto.
inline uint32_t ObHeaderFlagsIsTitleObject(uint16_t flags) {
  return (flags >> 4) & 1;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_OB_TITLE_OBJECT_H_
