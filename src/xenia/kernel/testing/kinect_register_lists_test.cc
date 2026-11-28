/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include "xenia/kernel/util/kinect_register_lists.h"

namespace {

using namespace xe::kernel::util;

TEST_CASE("Kinect registers: depth list as at 0x8017C6B8",
          "[kinectregisters]") {
  // The words of the kernel 17559 image.
  const uint32_t image[] = {0x00060000, 0x00120003, 0x00130001, 0x0014001E,
                            0x00160001, 0x00180000, 0x00020000, 0x01050000,
                            0x00240001, 0x002D0001, 0x00060002};
  REQUIRE(kKinectDepthStartRegisters.size() == 11);
  for (size_t i = 0; i < kKinectDepthStartRegisters.size(); ++i) {
    REQUIRE(KinectRegisterWord(kKinectDepthStartRegisters[i]) == image[i]);
  }
  // Depth mirroring (0x17) is left as the firmware has it.
  for (const auto& w : kKinectDepthStartRegisters) {
    REQUIRE(w.reg != 0x17);
  }
}

TEST_CASE("Kinect registers: color mode 1 list as at 0x8017C688",
          "[kinectregisters]") {
  const uint32_t image[] = {0x00050000, 0x000C0000, 0x000D0001,
                            0x000E001E, 0x00050001, 0x00470000};
  REQUIRE(kKinectColorStartRegisters.size() == 6);
  for (size_t i = 0; i < kKinectColorStartRegisters.size(); ++i) {
    REQUIRE(KinectRegisterWord(kKinectColorStartRegisters[i]) == image[i]);
  }
}

TEST_CASE("Kinect registers: color mode 3 list as at 0x8017C6A0",
          "[kinectregisters]") {
  const uint32_t image[] = {0x00050000, 0x000C0005, 0x000D0001,
                            0x000E000F, 0x00050001, 0x00470000};
  for (size_t i = 0; i < kKinectColorYuvStartRegisters.size(); ++i) {
    REQUIRE(KinectRegisterWord(kKinectColorYuvStartRegisters[i]) == image[i]);
  }
  REQUIRE(KinectColorFrameBytes(1) == 0x4B000);
  REQUIRE(KinectColorFrameBytes(3) == 0x96000);
  REQUIRE(KinectColorFrameBytes(0) == 0);
  REQUIRE(KinectColorFrameBytes(2) == 0);
}

}  // namespace
