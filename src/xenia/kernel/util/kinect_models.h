/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_MODELS_H_
#define XENIA_KERNEL_UTIL_KINECT_MODELS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {
namespace kinect_models {

// The Kinect devices kernel 17559's drivers take (vendor 045E).

// The camera (PsCam, table 0x8014EE14): 02AE, and 02BF, which streams from
// interface 0's alternate setting 1 (SET_INTERFACE at 0x801504CC, only for
// 02BF: 0x8014FD2C).
constexpr uint16_t kCameraPid = 0x02AE;
constexpr uint16_t kCameraAltPid = 0x02BF;
inline bool IsCameraPid(uint16_t pid) {
  return pid == kCameraPid || pid == kCameraAltPid;
}
inline bool CameraUsesAltSetting1(uint16_t pid) { return pid == kCameraAltPid; }

// The audio device with the 1473's motor (Mca, 0x800FDE1C/0x800FDE24).
inline bool IsAudioPid(uint16_t pid) { return pid == 0x02AD || pid == 0x02BE; }

// The 1414's motor (Detroit, 0x80156228): 02B0, or 02AF.
inline bool IsDetroitPid(uint16_t pid) { return pid == 0x02B0 || pid == 0x02AF; }

// XamNuiCameraGetTiltControllerType (xam 0x816FA088) through
// UsbdGetNatalHardwareVersion: 1 for the 1414 (Detroit), 2 for the 1473
// (Mca), 0 without a motor.
enum class TiltController : uint32_t { kNone = 0, kDetroit = 1, kMca = 2 };

}  // namespace kinect_models
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_MODELS_H_
