/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_DEPTH_TABLE_H_
#define XENIA_KERNEL_UTIL_DEPTH_TABLE_H_

#include <cstdint>
#include <vector>

namespace xe {
namespace kernel {
namespace util {

// PsCamDeviceRequest code 24 (kernel 17559, 0x8014E330): the table from raw
// 11-bit depth to millimeters a title asks for.
constexpr uint32_t kDepthTableEntries = 0x2000;
// Entries 1 to 2047 get a value; 0 and 2048 on stay 0.
constexpr uint32_t kDepthTableFilled = 2048;

struct DepthTableParams {
  // The sensor's fixed block (dev+5100, +5108, +5112) and const_shift
  // (dev+626).
  float dcmos_emitter_distance = 0.0f;
  float reference_distance = 0.0f;
  float reference_pixel_size = 0.0f;
  uint16_t const_shift = 0;
  // The sensor's own correction (dev+632 and dev+628).
  float sensor_scale = 1.0f;
  float sensor_offset = 0.0f;
  // The dashboard's field calibration, code 40 (dev+752 and dev+756).
  float field_scale = 1.0f;
  float field_offset = 0.0f;
};

// A scale outside 0.5 to 1.5 is taken as 1 with no offset, for the sensor's
// (0x80151D80) and the field calibration's (0x8014E37C) alike.
inline void DepthTableSaneScale(float& scale, float& offset) {
  if (scale > 1.5f || scale < 0.5f) {
    scale = 1.0f;
    offset = 0.0f;
  }
}

// libfreenect's freenect_raw_to_mm without its -0.375, then the two linear
// corrections, keeping only 800 < mm < 4000 (doubles at 0x8004F2A8-0x8004F2C8).
inline std::vector<uint16_t> BuildDepthTable(DepthTableParams p) {
  DepthTableSaneScale(p.sensor_scale, p.sensor_offset);
  DepthTableSaneScale(p.field_scale, p.field_offset);
  std::vector<uint16_t> table(kDepthTableEntries, 0);
  const double pixel = p.reference_pixel_size;
  const double distance = p.reference_distance;
  const double emitter = p.dcmos_emitter_distance;
  for (int32_t raw = 1; raw < int32_t(kDepthTableFilled); ++raw) {
    const double metric =
        double(raw - 4 * int32_t(p.const_shift)) * 0.25 * pixel;
    const double z =
        10.0 * (metric * distance / (emitter - metric) + distance);
    if (!(z > 0.0)) {
      continue;
    }
    const double mm =
        ((z - p.sensor_offset) / p.sensor_scale - p.field_offset) /
        p.field_scale;
    if (mm > 800.0 && mm < 4000.0) {
      table[raw] = uint16_t(int64_t(mm));
    }
  }
  return table;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_DEPTH_TABLE_H_
