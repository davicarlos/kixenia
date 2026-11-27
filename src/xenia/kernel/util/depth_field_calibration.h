/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_DEPTH_FIELD_CALIBRATION_H_
#define XENIA_KERNEL_UTIL_DEPTH_FIELD_CALIBRATION_H_

#include <array>
#include <cstdint>
#include <cstring>

#include "xenia/base/memory.h"

namespace xe {
namespace kernel {
namespace util {

// The depth field calibration (17559): 48 bytes, of which only the scale A
// at +0 and the offset B at +4, big-endian floats, mean anything.
using DepthFieldCalibration = std::array<uint8_t, 48>;

inline float DepthFieldScale(const DepthFieldCalibration& c) {
  return xe::load_and_swap<float>(c.data());
}
inline float DepthFieldOffset(const DepthFieldCalibration& c) {
  return xe::load_and_swap<float>(c.data() + 4);
}

// A = 1, B = 0: what the xam applies when the sensor has none (0x817FCA90).
inline DepthFieldCalibration DefaultDepthFieldCalibration() {
  DepthFieldCalibration c = {};
  xe::store_and_swap<float>(c.data(), 1.0f);
  return c;
}

// XamNuiStoreDepthCalibration keeps A and B and zeroes the rest
// (0x816F9AE0).
inline DepthFieldCalibration StoredDepthFieldCalibration(
    const DepthFieldCalibration& in) {
  DepthFieldCalibration c = {};
  std::memcpy(c.data(), in.data(), 8);
  return c;
}

// PsCam code 40 keeps the 48 bytes, and building the table rewrites a scale
// outside 0.5 to 1.5 as 1 with no offset (0x8014DE58), which code 44 then
// returns.
inline DepthFieldCalibration AppliedDepthFieldCalibration(
    const DepthFieldCalibration& in) {
  DepthFieldCalibration c = in;
  const float scale = DepthFieldScale(c);
  if (scale > 1.5f || scale < 0.5f) {
    xe::store_and_swap<float>(c.data(), 1.0f);
    xe::store_and_swap<float>(c.data() + 4, 0.0f);
  }
  return c;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_DEPTH_FIELD_CALIBRATION_H_
