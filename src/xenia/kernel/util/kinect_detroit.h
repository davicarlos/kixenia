/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_DETROIT_H_
#define XENIA_KERNEL_UTIL_KINECT_DETROIT_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {
namespace kinect_detroit {

// Model 1414's motor (Detroit, 045E:02B0/02AF) as kernel 17559 drives it:
// vendor control transfers on endpoint 0 (dispatcher 0x80157E50). Nothing of
// it was run on a 1414.
constexpr uint8_t kRequestOut = 0x40;
constexpr uint8_t kRequestIn = 0xC0;
constexpr uint8_t kSetTilt = 0x31;   // wValue = target in half degrees
constexpr uint8_t kStop = 0x30;      // xam's 0x33040
constexpr uint8_t kReadState = 0x32;  // 10 bytes
constexpr uint8_t kSetLed = 0x06;    // wValue = LED value
constexpr size_t kStateBytes = 10;

// Code 0x3314C clamps a target to the limits it learned, in half degrees:
// up to the upper one when moving up, down to the lower one otherwise
// (0x80157350 starts them at +66 and -66).
constexpr int32_t kLimitHalfDegrees = 66;
inline int16_t TiltTarget(int32_t degrees, int32_t current_half,
                          int32_t min_half = -kLimitHalfDegrees,
                          int32_t max_half = kLimitHalfDegrees) {
  int32_t target = 2 * degrees;
  if (target > current_half) {
    target = std::min(target, max_half);
  } else {
    target = std::max(target, min_half);
  }
  return int16_t(target);
}

// The state (0x80159164): accelerometer as big-endian s16 in bytes 2..7,
// the angle in half degrees in byte 8 (halved with srawi at 0x8015787C), the
// motor status in byte 9 (0 idle; the kernel ignores 5 and 6).
struct State {
  int16_t accelerometer[3];
  int8_t tilt_half_degrees;
  int8_t tilt_degrees;
  uint8_t motor_status;
};
inline State ParseState(const uint8_t* b) {
  State s;
  for (int i = 0; i < 3; ++i) {
    s.accelerometer[i] = int16_t(b[2 + 2 * i] << 8 | b[3 + 2 * i]);
  }
  s.tilt_half_degrees = int8_t(b[8]);
  s.tilt_degrees = int8_t(int8_t(b[8]) >> 1);
  s.motor_status = b[9];
  return s;
}

// The status byte in the 1473's flag terms, which xam reads: bit 0 while the
// motor moves (status 4, libfreenect's MOVING), and 0x4, the event that makes
// xam forget the floor, once when a movement ends. Other statuses (1 at a
// limit, the faults) are not movement. |was_moving| carries the last call's.
constexpr uint8_t kStatusMoving = 4;
constexpr uint32_t kFlagMoving = 0x1;
constexpr uint32_t kFlagMotorEvent = 0x4;
inline uint32_t MotorFlags(uint8_t status, bool& was_moving) {
  const bool moving = status == kStatusMoving;
  uint32_t flags = moving ? kFlagMoving : 0;
  if (was_moving && !moving) {
    flags |= kFlagMotorEvent;
  }
  was_moving = moving;
  return flags;
}

// The LED: xam 0x8180CD08 sends, for the same abstract states, Detroit
// values {0, 2, 1, 4} where it sends Mca's {1, 4, 3, 2}; so Mca's off, red,
// green and blinking green are Detroit's 0, 2, 1 and 4.
inline uint16_t LedValue(uint32_t mca_led) {
  switch (mca_led) {
    case 1:
      return 0;
    case 4:
      return 2;
    case 3:
      return 1;
    case 2:
    default:
      return 4;
  }
}

// The kernel polls the state every 15 ms and averages the accelerometer over
// the last 30 and 60 readings (0x80156454, 0x801578F0): the filtered and the
// gravity values xam reports.
constexpr uint32_t kPollMs = 15;
class GravityFilter {
 public:
  void Add(const int16_t sample[3]) {
    for (int i = 0; i < 3; ++i) {
      ring_[next_][i] = sample[i];
    }
    next_ = (next_ + 1) % kSize;
    count_ = std::min<size_t>(count_ + 1, kSize);
  }
  void Average(size_t window, int16_t out[3]) const {
    const size_t n = std::min(window, count_);
    for (int i = 0; i < 3; ++i) {
      int32_t sum = 0;
      for (size_t k = 0; k < n; ++k) {
        sum += ring_[(next_ + kSize - 1 - k) % kSize][i];
      }
      out[i] = n ? int16_t(sum / int32_t(n)) : 0;
    }
  }

 private:
  static constexpr size_t kSize = 60;
  std::array<std::array<int16_t, 3>, kSize> ring_ = {};
  size_t next_ = 0;
  size_t count_ = 0;
};

}  // namespace kinect_detroit
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_DETROIT_H_
