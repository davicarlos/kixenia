/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_STARTUP_H_
#define XENIA_KERNEL_UTIL_KINECT_STARTUP_H_

#include <cstddef>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {
namespace kinect_startup {

// The camera's startup sequencer in kernel 17559 (0x8015200C, parser
// 0x80151B70). Reply lengths count every byte after the 8-byte 'RB' header,
// the 2-byte status included; the data the parser reads starts after it
// (+1034 in the reply buffer).
constexpr size_t kReplyStatusBytes = 2;

// GM commands without payload, in the console's order: version (step 0),
// then the sensor's description (step 1); the ready poll (steps 7 to 9).
constexpr uint16_t kCommandVersion = 0x00;
constexpr uint16_t kCommandSensorInfo = 0x80;
constexpr uint16_t kCommandStatus = 0x8D;

// Shortest replies the parser takes (0x80151BF0, 0x80151C5C, 0x80151F30).
constexpr size_t kVersionReplyMin = 18;
constexpr size_t kSensorInfoReplyMin = 16;
constexpr size_t kStatusReplyMin = 18;

// A failed or short reply sends the same step again while the count of
// failures is at most 3: four sends, then the sensor fails with 0xC000009C
// (0x80151F94-0x80151FB4).
constexpr int kStepAttempts = 4;

// Step 9 waits 800 ms before step 8 asks again (0x80150D18); there is no
// limit on the rounds (only step 7 writes ctx+512).
constexpr uint32_t kStatusPollMs = 800;
// The emitter-ready bit of the status's first little-endian word: step 8
// goes on to step 10 when it is set (0x80151F3C-0x80151F4C).
constexpr uint32_t kReadyBit = 0x00080000;

inline uint32_t LoadLe32(const uint8_t* p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 |
         uint32_t(p[3]) << 24;
}
inline uint16_t LoadLe16(const uint8_t* p) {
  return uint16_t(p[0] | p[1] << 8);
}

// Whether a GM 0x8D reply of |length| bytes says the sensor is ready. A reply
// too short for the parser is a failure, not a "not ready".
enum class StatusReply { kFailed, kNotReady, kReady };
inline StatusReply ParseStatusReply(const uint8_t* reply, size_t length) {
  if (length < kStatusReplyMin) {
    return StatusReply::kFailed;
  }
  return (LoadLe32(reply + kReplyStatusBytes) & kReadyBit)
             ? StatusReply::kReady
             : StatusReply::kNotReady;
}

// GM 0x80's u16 at data +4 picks the color sensor's register set: 2 for the
// table at 0x8017CCC4, 4 for 0x8017CBEC (0x801548B0, 0x801531F0); 0 when the
// reply is too short.
inline uint16_t ColorImplementation(const uint8_t* reply, size_t length) {
  if (length < kSensorInfoReplyMin) {
    return 0;
  }
  return LoadLe16(reply + kReplyStatusBytes + 4);
}

}  // namespace kinect_startup
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_STARTUP_H_
