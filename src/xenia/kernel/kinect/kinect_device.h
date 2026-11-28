/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_KINECT_KINECT_DEVICE_H_
#define XENIA_KERNEL_KINECT_KINECT_DEVICE_H_

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "xenia/hid/kinect/usb_audio.h"
#include "xenia/hid/kinect/usb_camera.h"

namespace xe {
namespace kernel {
namespace kinect {

// The Kinect sensor the emulator gives titles: a connected Kinect v1 when
// allow_kinect_camera is set, a recording with kinect_replay_path, or none.
// It is opened the first time a title uses its Kinect, so that other titles
// leave the device to the host.
//
// On the console the kernel owns the sensor's three USB functions: the camera
// (PsCamDeviceRequest), the audio device, which also drives model 1473's motor
// (McaDeviceRequest), and model 1414's hub with its own motor
// (DetroitDeviceRequest). Here too: the 1414's motor device when there is
// one, else the audio device.
class KinectDevice {
 public:
  KinectDevice();
  ~KinectDevice();

  bool camera_present() const { return camera_ != nullptr; }
  bool audio_present() const { return audio_ != nullptr; }
  bool is_recording() const { return is_recording_; }
  // False while a live sensor is off the USB bus: unplugged, or its power
  // dropped. It is opened again when it comes back, without restarting.
  bool connected() const { return !disconnected_; }

  // The camera, with the calibration it reports and its newest frames.
  hid::kinect::UsbCamera* camera() const { return camera_.get(); }
  // Called from a camera thread whenever a frame arrives.
  void SetFrameListener(std::function<void()> listener);

  // XamNuiCameraGetTiltControllerType's answer: 1 with model 1414's motor
  // (Detroit), 2 otherwise, as a 1473's (Mca) or a recording's.
  uint32_t tilt_controller_type() const { return detroit_ ? 1 : 2; }

  // The motor, LED and accelerometer: model 1414's own device when there is
  // one, else model 1473's through the audio device.
  bool SetTiltAngle(int32_t degrees);
  bool StopTilt();
  bool ReadMotorState(hid::kinect::UsbAudio::State& state);
  bool SetLed(hid::kinect::UsbAudio::Led led);

  // CEMD messages to the audio firmware (array calibration, beam angle).
  bool SendAudioMessage(const std::vector<uint8_t>& message);
  // Sends the microphone array calibration from kinect_audio_calibration_path
  // (the console's MicArrayCalibrate.data, made by the Kinect Tuner's audio
  // check) as CEMD 0. False without one.
  bool SendAudioCalibration();

  // The microphone array: four raw channels and the processed one, 256
  // samples at 16 kHz per window.
  bool StartMicrophones(std::function<void()> on_window);
  void StopMicrophones();
  bool ReadMicrophoneWindow(uint64_t& next,
                            hid::kinect::UsbAudio::MicrophoneWindow& window);

  // The camera's 12-character serial number, empty without a sensor.
  const std::string& serial_number();

 private:
  void OnFrame();
  // Watches a live sensor and opens it again after it leaves the bus.
  void WatchConnection();
  bool Reconnect();

  std::unique_ptr<hid::kinect::UsbCamera> camera_;
  std::unique_ptr<hid::kinect::UsbAudio> audio_;
  // Model 1414's motor, which has a device of its own.
  std::unique_ptr<hid::kinect::UsbMotor> detroit_;
  bool is_recording_ = false;
  std::mutex listener_mutex_;
  std::function<void()> frame_listener_;
  // The audio device takes one control transfer at a time.
  std::mutex audio_mutex_;
  std::once_flag serial_once_;
  std::string serial_number_;
  // The audio firmware, uploaded again when the sensor comes back.
  std::vector<uint8_t> audio_firmware_;
  std::atomic<bool> disconnected_ = false;
  std::thread watcher_;
  std::mutex watcher_mutex_;
  std::condition_variable watcher_wake_;
  bool watching_ = false;
};

}  // namespace kinect
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_KINECT_KINECT_DEVICE_H_
