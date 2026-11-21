/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_HID_DEADZONE_H_
#define XENIA_HID_DEADZONE_H_

#include <cmath>
#include <cstdint>

namespace xe {
namespace hid {

// Whether an axis value is inside its dead zone. The threshold is the sine or
// cosine of the stick's angle times the zone's size, which is negative when the
// stick points down or left; the zone is the same on both sides of the centre,
// so only its size counts. With the sign kept, "value > -threshold && value <
// threshold" can never be true for such a threshold, and the dead zone only
// worked with the stick up and to the right.
inline bool IsInsideDeadzone(int16_t value, double threshold) {
  const double size = std::abs(threshold);
  return value > -size && value < size;
}

}  // namespace hid
}  // namespace xe

#endif  // XENIA_HID_DEADZONE_H_
