/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KINECT_POWER_H_
#define XENIA_KERNEL_UTIL_KINECT_POWER_H_

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

namespace xe {
namespace kernel {
namespace util {
namespace kinect_power {

// When the emulator has the Kinect on: from the first time a title calls the
// sensor (XamNui*, PsCamDeviceRequest, the microphone array, the echo
// cancellation client) until the title ends or the emulator closes.
enum class Power : uint8_t {
  kOff,
  kOn,
};

// The LED in model 1473's terms (firmware command 0x10); model 1414's values
// come from kinect_detroit::LedValue.
constexpr uint32_t kLedOff = 1;
constexpr uint32_t kLedBlinkingGreen = 2;
constexpr uint32_t kLedGreen = 3;
constexpr uint32_t kLedRed = 4;

// Green while a title has the sensor, as on the console; off once nothing
// uses it, so a sensor the emulator let go of doesn't look in use.
constexpr uint32_t LedFor(Power power) {
  return power == Power::kOn ? kLedGreen : kLedOff;
}

// Putting a sensor away: the camera's streams first (that also turns off the
// depth projector), then the microphone streams, the motor and the LED, which
// need the audio device's interface, and the USB interfaces last.
enum class Step : uint8_t {
  kStopCamera,
  kStopMicrophones,
  kStopMotor,
  kLedOff,
  kReleaseInterfaces,
};
constexpr std::array<Step, 5> kPowerDownSteps = {
    Step::kStopCamera, Step::kStopMicrophones, Step::kStopMotor,
    Step::kLedOff, Step::kReleaseInterfaces};

// The sensor is put away once, by whichever of the destructor, the exit
// handler and the termination signal handler gets there first.
class PowerDownLatch {
 public:
  // True for the first caller only.
  bool Enter() { return !entered_.exchange(true); }
  bool entered() const { return entered_; }
  // A sensor opened again (the next title) can be put away again.
  void Reset() { entered_ = false; }

 private:
  std::atomic<bool> entered_ = false;
};

// Takes the lock unless another thread keeps it longer than `timeout`, as a
// title thread in the middle of a USB command may when the emulator exits: the
// exit goes on without that step rather than hang.
template <typename Mutex>
bool LockWithin(Mutex& mutex, std::chrono::milliseconds timeout,
                std::chrono::milliseconds poll = std::chrono::milliseconds(5)) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (!mutex.try_lock()) {
    if (std::chrono::steady_clock::now() >= deadline) {
      return false;
    }
    std::this_thread::sleep_for(poll);
  }
  return true;
}

}  // namespace kinect_power
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KINECT_POWER_H_
