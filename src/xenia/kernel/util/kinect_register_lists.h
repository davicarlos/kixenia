/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_REGISTER_LISTS_H_
#define XENIA_KERNEL_UTIL_KINECT_REGISTER_LISTS_H_

#include <array>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// The camera registers (GM 0x03) the kernel 17559 writes when a stream starts,
// pair by pair through 0x801528A8, before it opens the isochronous endpoints
// (0x801501E8).
struct KinectRegisterWrite {
  uint16_t reg;
  uint16_t value;
};

// Depth, 11-bit packed 640x480 at 30 fps (0x8017C6B8, 11 pairs, sent from
// 0x801503C8 when ctx+520 is 3). It turns on 0x16 and 0x2D and writes 0x18,
// 0x02 and 0x24; it never writes 0x17.
constexpr std::array<KinectRegisterWrite, 11> kKinectDepthStartRegisters = {{
    {0x06, 0x00},   // Stop depth.
    {0x12, 0x03},   // 11-bit packed.
    {0x13, 0x01},   // 640x480.
    {0x14, 0x1E},   // 30 fps.
    {0x16, 0x01},
    {0x18, 0x00},
    {0x02, 0x00},
    {0x105, 0x00},  // Projector auto-cycle off.
    {0x24, 0x01},
    {0x2D, 0x01},
    {0x06, 0x02},   // Start depth.
}};

// Color mode 1, Bayer 640x480 at 30 fps (0x8017C688, picked at 0x801502E8);
// mode 3 is 0x8017C6A0 with 0C<-5 and 0E<-0F.
constexpr std::array<KinectRegisterWrite, 6> kKinectColorStartRegisters = {{
    {0x05, 0x00},  // Stop color.
    {0x0C, 0x00},  // Bayer.
    {0x0D, 0x01},  // 640x480.
    {0x0E, 0x1E},  // 30 fps.
    {0x05, 0x01},  // Start color.
    {0x47, 0x00},  // Color mirroring off.
}};

// How the lists sit in the kernel image: {reg, value} as two big-endian u16.
constexpr uint32_t KinectRegisterWord(const KinectRegisterWrite& w) {
  return uint32_t(w.reg) << 16 | w.value;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_REGISTER_LISTS_H_
