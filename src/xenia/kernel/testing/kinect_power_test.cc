/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "third_party/catch/include/catch.hpp"

#include <atomic>
#include <mutex>
#include <thread>

#include "xenia/kernel/util/kinect_detroit.h"
#include "xenia/kernel/util/kinect_power.h"

namespace {

using namespace xe::kernel::util::kinect_power;
namespace detroit = xe::kernel::util::kinect_detroit;

TEST_CASE("Kinect power: green while on, off after", "[kinectpower]") {
  REQUIRE(LedFor(Power::kOn) == kLedGreen);
  REQUIRE(LedFor(Power::kOff) == kLedOff);
  // Never the blinking green of a sensor nobody set up.
  REQUIRE(LedFor(Power::kOn) != kLedBlinkingGreen);
  REQUIRE(LedFor(Power::kOff) != kLedBlinkingGreen);
  // The same states on model 1414's motor: 1 green, 0 off.
  REQUIRE(detroit::LedValue(LedFor(Power::kOn)) == 1);
  REQUIRE(detroit::LedValue(LedFor(Power::kOff)) == 0);
}

TEST_CASE("Kinect power: the order the sensor is put away in",
          "[kinectpower]") {
  REQUIRE(kPowerDownSteps.front() == Step::kStopCamera);
  REQUIRE(kPowerDownSteps.back() == Step::kReleaseInterfaces);
  auto position = [](Step step) {
    for (size_t i = 0; i < kPowerDownSteps.size(); ++i) {
      if (kPowerDownSteps[i] == step) {
        return i;
      }
    }
    return kPowerDownSteps.size();
  };
  // The motor and the LED go through the audio device's interface.
  REQUIRE(position(Step::kStopMicrophones) < position(Step::kStopMotor));
  REQUIRE(position(Step::kStopMotor) < position(Step::kReleaseInterfaces));
  REQUIRE(position(Step::kLedOff) < position(Step::kReleaseInterfaces));
}

TEST_CASE("Kinect power: put away once", "[kinectpower]") {
  PowerDownLatch latch;
  REQUIRE_FALSE(latch.entered());
  REQUIRE(latch.Enter());
  REQUIRE_FALSE(latch.Enter());
  REQUIRE(latch.entered());
  latch.Reset();
  REQUIRE(latch.Enter());
}

TEST_CASE("Kinect power: a lock held too long is given up", "[kinectpower]") {
  std::mutex mutex;
  REQUIRE(LockWithin(mutex, std::chrono::milliseconds(50)));
  mutex.unlock();

  // Held by another thread for the whole wait.
  std::mutex held;
  held.lock();
  const auto start = std::chrono::steady_clock::now();
  bool taken = true;
  std::thread waiter(
      [&]() { taken = LockWithin(held, std::chrono::milliseconds(30)); });
  waiter.join();
  REQUIRE_FALSE(taken);
  REQUIRE(std::chrono::steady_clock::now() - start >=
          std::chrono::milliseconds(30));
  held.unlock();

  // Let go of during the wait, by the thread that took it.
  std::atomic<bool> holding = false;
  std::thread releaser([&]() {
    held.lock();
    holding = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    held.unlock();
  });
  while (!holding) {
    std::this_thread::yield();
  }
  REQUIRE(LockWithin(held, std::chrono::milliseconds(2000)));
  held.unlock();
  releaser.join();
}

}  // namespace
