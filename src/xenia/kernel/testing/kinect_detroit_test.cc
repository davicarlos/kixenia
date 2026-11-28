/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/kinect_detroit.h"
#include "xenia/kernel/util/kinect_models.h"

namespace {

using namespace xe::kernel::util::kinect_detroit;
namespace models = xe::kernel::util::kinect_models;

TEST_CASE("Kinect models: the PIDs the kernel takes", "[kinectmodels]") {
  REQUIRE(models::IsCameraPid(0x02AE));
  REQUIRE(models::IsCameraPid(0x02BF));
  REQUIRE_FALSE(models::IsCameraPid(0x02C3));
  REQUIRE(models::CameraUsesAltSetting1(0x02BF));
  REQUIRE_FALSE(models::CameraUsesAltSetting1(0x02AE));
  REQUIRE(models::IsAudioPid(0x02AD));
  REQUIRE(models::IsAudioPid(0x02BE));
  REQUIRE_FALSE(models::IsAudioPid(0x02C3));
  REQUIRE(models::IsDetroitPid(0x02B0));
  REQUIRE(models::IsDetroitPid(0x02AF));
}

TEST_CASE("Kinect Detroit: tilt in half degrees, clamped as 0x3314C",
          "[kinectdetroit]") {
  REQUIRE(TiltTarget(10, 0) == 20);
  REQUIRE(TiltTarget(-27, 0) == -54);
  REQUIRE(TiltTarget(40, 0) == 66);    // up: to the upper limit
  REQUIRE(TiltTarget(-40, 0) == -66);  // down: to the lower one
  // A learned limit applies only in its direction.
  REQUIRE(TiltTarget(30, 0, -66, 50) == 50);
  REQUIRE(TiltTarget(-30, 60, -50, 50) == -50);
}

TEST_CASE("Kinect Detroit: the 10-byte state", "[kinectdetroit]") {
  const uint8_t b[10] = {0, 0, 0x01, 0x02, 0xFF, 0xFE, 0x03, 0x33, 0xF5, 4};
  const auto s = ParseState(b);
  REQUIRE(s.accelerometer[0] == 0x0102);
  REQUIRE(s.accelerometer[1] == -2);
  REQUIRE(s.accelerometer[2] == 0x0333);
  REQUIRE(s.tilt_half_degrees == -11);
  REQUIRE(s.tilt_degrees == -6);  // arithmetic shift, as srawi
  REQUIRE(s.motor_status == 4);
}

TEST_CASE("Kinect Detroit: status in the 1473's flag terms",
          "[kinectdetroit]") {
  bool was_moving = false;
  REQUIRE(MotorFlags(0, was_moving) == 0);
  REQUIRE(MotorFlags(4, was_moving) == kFlagMoving);
  REQUIRE(MotorFlags(4, was_moving) == kFlagMoving);
  // The movement ends, at a limit here: the event once, no movement.
  REQUIRE(MotorFlags(1, was_moving) == kFlagMotorEvent);
  REQUIRE(MotorFlags(1, was_moving) == 0);
}

TEST_CASE("Kinect Detroit: LED values from xam's table", "[kinectdetroit]") {
  REQUIRE(LedValue(1) == 0);  // off
  REQUIRE(LedValue(4) == 2);  // red
  REQUIRE(LedValue(3) == 1);  // green
  REQUIRE(LedValue(2) == 4);  // blinking green
}

TEST_CASE("Kinect Detroit: 30 and 60 reading averages", "[kinectdetroit]") {
  GravityFilter f;
  for (int16_t v = 1; v <= 60; ++v) {
    const int16_t s[3] = {v, int16_t(2 * v), 0};
    f.Add(s);
  }
  int16_t out[3];
  f.Average(30, out);
  REQUIRE(out[0] == (31 + 60) / 2);  // the last 30: 31..60
  f.Average(60, out);
  REQUIRE(out[0] == (1 + 60) / 2);
  REQUIRE(out[1] == 61);
}

}  // namespace
