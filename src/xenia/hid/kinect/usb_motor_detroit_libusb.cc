/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

// Model 1414's motor ("Detroit", 045E:02B0 or 02AF) as kernel 17559 drives
// it (DetroitDeviceRequest, dispatcher 0x80157E50): vendor control transfers
// on endpoint 0, the state polled every 15 ms. Written from the kernel only;
// it was not run on a 1414.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>

#include "xenia/base/logging.h"
#include "xenia/hid/kinect/usb_audio.h"
#include "xenia/kernel/util/kinect_detroit.h"
#include "xenia/kernel/util/kinect_models.h"

#include "third_party/libusb/libusb/libusb.h"

namespace xe {
namespace hid {
namespace kinect {

namespace {

namespace detroit = kernel::util::kinect_detroit;

constexpr uint16_t kVendorId = 0x045E;
constexpr unsigned int kTimeoutMs = 250;
// The Windows runtime leaves at least 10 ms between motor commands.
constexpr auto kCommandGap = std::chrono::milliseconds(10);

class UsbMotorDetroit : public UsbMotor {
 public:
  ~UsbMotorDetroit() override {
    polling_ = false;
    if (poller_.joinable()) {
      poller_.join();
    }
    if (handle_) {
      libusb_close(handle_);
    }
    if (context_) {
      libusb_exit(context_);
    }
  }

  bool Open() {
    if (libusb_init(&context_) < 0) {
      context_ = nullptr;
      return false;
    }
    libusb_device** devices;
    const ssize_t count = libusb_get_device_list(context_, &devices);
    if (count < 0) {
      return false;
    }
    for (const uint16_t wanted : {uint16_t(0x02B0), uint16_t(0x02AF)}) {
      for (ssize_t i = 0; i < count && !handle_; ++i) {
        libusb_device_descriptor descriptor;
        if (libusb_get_device_descriptor(devices[i], &descriptor) < 0 ||
            descriptor.idVendor != kVendorId ||
            descriptor.idProduct != wanted) {
          continue;
        }
        if (libusb_open(devices[i], &handle_) < 0) {
          XELOGW("Kinect: cannot open the 1414 motor ({:04X})", wanted);
          handle_ = nullptr;
        }
      }
    }
    libusb_free_device_list(devices, 1);
    if (!handle_) {
      return false;
    }
    XELOGI("Kinect: model 1414 motor open");
    polling_ = true;
    poller_ = std::thread([this]() { Poll(); });
    return true;
  }

  bool SetTiltAngle(int32_t degrees) override {
    std::lock_guard<std::mutex> lock(mutex_);
    const int16_t target =
        detroit::TiltTarget(degrees, current_half_degrees_);
    return Control(detroit::kRequestOut, detroit::kSetTilt, uint16_t(target),
                   nullptr, 0);
  }

  // xam's 0x33040: request 0x30, no re-aim.
  bool StopMovement() override {
    std::lock_guard<std::mutex> lock(mutex_);
    return Control(detroit::kRequestOut, detroit::kStop, 0, nullptr, 0);
  }

  bool SetLed(UsbAudio::Led led) override {
    std::lock_guard<std::mutex> lock(mutex_);
    return Control(detroit::kRequestOut, detroit::kSetLed,
                   detroit::LedValue(uint32_t(led)), nullptr, 0);
  }

  bool connected() const override { return !lost_; }

  bool ReadState(UsbAudio::State& state) override {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!have_state_ || lost_) {
      return false;
    }
    state = state_;
    state_.flags &= ~detroit::kFlagMotorEvent;
    return true;
  }

 private:
  // Expects mutex_ held.
  bool Control(uint8_t type, uint8_t request, uint16_t value, uint8_t* data,
               uint16_t length) {
    std::this_thread::sleep_until(last_command_ + kCommandGap);
    const int result = libusb_control_transfer(handle_, type, request, value,
                                               0, data, length, kTimeoutMs);
    last_command_ = std::chrono::steady_clock::now();
    if (result == LIBUSB_ERROR_NO_DEVICE) {
      lost_ = true;
    }
    return result == int(length);
  }

  void Poll() {
    while (polling_) {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        uint8_t raw[detroit::kStateBytes] = {};
        if (Control(detroit::kRequestIn, detroit::kReadState, 0, raw,
                    uint16_t(sizeof(raw)))) {
          const auto parsed = detroit::ParseState(raw);
          filter_.Add(parsed.accelerometer);
          for (int i = 0; i < 3; ++i) {
            state_.accelerometer[i] = parsed.accelerometer[i];
          }
          filter_.Average(30, state_.filtered);
          filter_.Average(60, state_.gravity);
          state_.tilt_angle = parsed.tilt_degrees;
          // The event bit stays until ReadState hands it out.
          state_.flags = (state_.flags & detroit::kFlagMotorEvent) |
                         detroit::MotorFlags(parsed.motor_status, was_moving_);
          current_half_degrees_ = parsed.tilt_half_degrees;
          have_state_ = true;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(detroit::kPollMs));
    }
  }

  libusb_context* context_ = nullptr;
  libusb_device_handle* handle_ = nullptr;
  std::mutex mutex_;
  std::chrono::steady_clock::time_point last_command_;
  std::atomic<bool> polling_ = false;
  std::atomic<bool> lost_ = false;
  std::thread poller_;
  detroit::GravityFilter filter_;
  UsbAudio::State state_ = {};
  bool have_state_ = false;
  bool was_moving_ = false;
  int32_t current_half_degrees_ = 0;
};

}  // namespace

std::unique_ptr<UsbMotor> UsbMotor::OpenDetroit() {
  auto motor = std::make_unique<UsbMotorDetroit>();
  if (!motor->Open()) {
    return nullptr;
  }
  return motor;
}

}  // namespace kinect
}  // namespace hid
}  // namespace xe
