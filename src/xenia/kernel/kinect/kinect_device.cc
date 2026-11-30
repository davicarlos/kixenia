/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/kinect/kinect_device.h"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>

#include "xenia/base/platform.h"
#if XE_PLATFORM_WIN32
#include "xenia/base/platform_win.h"
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include "xenia/base/cvar.h"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/memory.h"
#include "xenia/base/string.h"
#include "xenia/vfs/devices/xcontent_container_device.h"
#include "xenia/vfs/entry.h"
#include "xenia/vfs/file.h"

DEFINE_bool(allow_kinect_camera, false,
            "Give titles a connected Kinect for Xbox 360 (model 1473): its "
            "depth and color cameras, microphone array and motor.",
            "HID");

DEFINE_bool(kinect_use_usbdk, true,
            "Access the Kinect through UsbDk, which borrows it from its "
            "Windows driver while the emulator runs. When disabled, the "
            "camera must use the WinUSB driver. Windows only; Linux uses "
            "usbfs and detaches the kernel driver itself.",
            "HID");

DEFINE_path(kinect_replay_path, "",
            "Play the Kinect recording in this directory (made with "
            "xenia-kinect-camera-test --record_dir) instead of a connected "
            "Kinect.",
            "HID");

DEFINE_path(kinect_audio_firmware_path, "",
            "Microsoft's Kinect audio firmware, uploaded to the sensor when it "
            "opens: audios.bin, or the Xbox 360 system update package that "
            "carries it ($SystemUpdate/FFFE07DF00000001). Without it the "
            "microphones and model 1473's motor don't work.",
            "HID");

DEFINE_path(kinect_audio_calibration_path, "",
            "The console's Kinect microphone array calibration "
            "(MicArrayCalibrate.data from the MicArrayCalibrate.mec system "
            "package), sent to the sensor when it opens.",
            "HID");

namespace xe {
namespace kernel {
namespace kinect {

namespace {

namespace power = util::kinect_power;

// How long putting the sensor away waits for a title thread in the middle of
// a USB command before it goes on without that step.
constexpr auto kPowerDownLockTimeout = std::chrono::milliseconds(500);

// The sensors that are on, for the handlers that put them away when the
// emulator ends without running destructors.
std::mutex g_devices_mutex;
std::vector<KinectDevice*> g_devices;
// PowerDowns under way on any thread, which a termination signal waits for
// (a title ending as the signal comes has already left g_devices).
std::atomic<int> g_powering_down = 0;
constexpr auto kPowerDownWaitTimeout = std::chrono::seconds(5);
constexpr auto kCameraReconnectTimeout = std::chrono::seconds(3);

void PowerDownAll() {
  std::unique_lock<std::mutex> lock(g_devices_mutex, std::defer_lock);
  if (!power::LockWithin(lock, std::chrono::seconds(1))) {
    return;
  }
  for (KinectDevice* device : g_devices) {
    device->PowerDown();
  }
  // The emulator flushed its log before quick_exit ran this.
  if (!g_devices.empty()) {
    xe::FlushLog();
  }
}

#if !XE_PLATFORM_WIN32
// A termination signal (Ctrl+C, closing the terminal, kill) would end the
// emulator with the sensor still on: its handler only wakes this thread,
// which puts the sensors away and lets the signal end the process as it would
// have. Signals someone else already handles or ignores are left alone.
int g_signal_pipe[2] = {-1, -1};

void OnTerminationSignal(int signal_number) {
  const uint8_t byte = uint8_t(signal_number);
  [[maybe_unused]] const ssize_t written = write(g_signal_pipe[1], &byte, 1);
}

void WatchTerminationSignals() {
  uint8_t byte;
  ssize_t result;
  do {
    result = read(g_signal_pipe[0], &byte, 1);
  } while (result < 0 && errno == EINTR);
  if (result != 1) {
    return;
  }
  const int signal_number = byte;
  XELOGI("Kinect: putting the sensor away before signal {} ends the emulator",
         signal_number);
  PowerDownAll();
  const auto deadline = std::chrono::steady_clock::now() + kPowerDownWaitTimeout;
  while (g_powering_down > 0 && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  xe::FlushLog();
  struct sigaction action = {};
  action.sa_handler = SIG_DFL;
  sigemptyset(&action.sa_mask);
  sigaction(signal_number, &action, nullptr);
  kill(getpid(), signal_number);
}

void InstallTerminationSignalHandlers() {
  if (pipe(g_signal_pipe) != 0) {
    return;
  }
  for (int fd : g_signal_pipe) {
    fcntl(fd, F_SETFD, FD_CLOEXEC);
  }
  bool installed = false;
  for (int signal_number : {SIGINT, SIGTERM, SIGHUP}) {
    struct sigaction current = {};
    if (sigaction(signal_number, nullptr, &current) != 0 ||
        (current.sa_flags & SA_SIGINFO) || current.sa_handler != SIG_DFL) {
      continue;
    }
    struct sigaction action = {};
    action.sa_handler = OnTerminationSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    installed |= sigaction(signal_number, &action, nullptr) == 0;
  }
  if (installed) {
    std::thread(WatchTerminationSignals).detach();
  }
}
#endif

#if XE_PLATFORM_WIN32
// Ctrl+C or closing the console ends the process through ExitProcess, which
// runs neither exit handler.
BOOL WINAPI OnConsoleControl(DWORD event) {
  switch (event) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT: {
      PowerDownAll();
      const auto deadline =
          std::chrono::steady_clock::now() + kPowerDownWaitTimeout;
      while (g_powering_down > 0 &&
             std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
      xe::FlushLog();
      break;
    }
    default:
      break;
  }
  // The default handler ends the process as before.
  return FALSE;
}
#endif

void RegisterDevice(KinectDevice* device) {
  static std::once_flag handlers_installed;
  std::call_once(handlers_installed, []() {
    // The emulator closes with std::quick_exit, which skips destructors;
    // some paths use std::exit.
    std::at_quick_exit(PowerDownAll);
    std::atexit(PowerDownAll);
#if XE_PLATFORM_WIN32
    SetConsoleCtrlHandler(OnConsoleControl, TRUE);
#else
    InstallTerminationSignalHandlers();
#endif
  });
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  g_devices.push_back(device);
}

void UnregisterDevice(KinectDevice* device) {
  std::lock_guard<std::mutex> lock(g_devices_mutex);
  g_devices.erase(std::remove(g_devices.begin(), g_devices.end(), device),
                  g_devices.end());
}

// audios.bin itself, or read out of the system update package it ships in.
std::vector<uint8_t> ReadAudioFirmware(const std::filesystem::path& path) {
  std::vector<uint8_t> image;
  auto header = vfs::XContentContainerDevice::ReadContainerHeader(path);
  if (header && header->content_header.is_magic_valid()) {
    auto device = vfs::XContentContainerDevice::CreateContentDevice("", path);
    if (!device || !device->Initialize()) {
      return image;
    }
    vfs::Entry* entry =
        static_cast<vfs::Device&>(*device).ResolvePath("audios.bin");
    vfs::File* file = nullptr;
    if (!entry ||
        entry->Open(xe::filesystem::FileAccess::kFileReadData, &file) !=
            X_STATUS_SUCCESS) {
      return image;
    }
    image.resize(entry->size());
    size_t bytes_read = 0;
    if (file->ReadSync(image, 0, &bytes_read) != X_STATUS_SUCCESS ||
        bytes_read != image.size()) {
      image.clear();
    }
    file->Destroy();
    return image;
  }
  if (FILE* file = xe::filesystem::OpenFile(path, "rb")) {
    uint8_t buffer[0x4000];
    size_t read;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
      image.insert(image.end(), buffer, buffer + read);
    }
    std::fclose(file);
  }
  return image;
}

}  // namespace

KinectDevice::KinectDevice() {
  // A recording replaces the whole sensor, so it needs no hardware and no
  // allow_kinect_camera; it has no microphones or motor.
  auto on_frame = [this]() { OnFrame(); };
  if (!cvars::kinect_replay_path.empty()) {
    camera_ = hid::kinect::UsbCamera::OpenRecording(cvars::kinect_replay_path,
                                                    on_frame);
    is_recording_ = camera_ != nullptr;
    XELOGI("Kinect: {}", camera_ ? "playing a recording"
                                 : "no recording in kinect_replay_path");
    return;
  }
  if (!cvars::allow_kinect_camera) {
    return;
  }
  // The audio device runs Microsoft's firmware, which must be uploaded before
  // it shows up with its microphones and motor.
  if (!cvars::kinect_audio_firmware_path.empty()) {
    audio_firmware_ = ReadAudioFirmware(cvars::kinect_audio_firmware_path);
    const std::vector<uint8_t>& image = audio_firmware_;
    if (image.empty()) {
      XELOGE("Kinect: cannot read the audio firmware from {}",
             xe::strip_pii(
                 xe::path_to_utf8(cvars::kinect_audio_firmware_path)));
    } else {
      XELOGI("Kinect: uploading the {}-byte audio firmware", image.size());
      hid::kinect::LoadAudioFirmware(image);
    }
  }
  // The console's own measurement of its microphone array, for the
  // firmware's array processing. Optional.
  audio_ = hid::kinect::UsbAudio::Open();
  detroit_ = hid::kinect::UsbMotor::OpenDetroit();
  if (audio_ && !cvars::kinect_audio_calibration_path.empty()) {
    SendAudioCalibration();
  }
  camera_ = hid::kinect::UsbCamera::Open(cvars::kinect_use_usbdk, on_frame);
  XELOGI("Kinect: camera {}, audio device {}", camera_ ? "open" : "not found",
         audio_ ? "open" : "not found");
  if (camera_ || audio_ || detroit_) {
    RegisterDevice(this);
    ShowPowerLed();
  }
  if (camera_ || audio_) {
    watching_ = true;
    watcher_ = std::thread([this]() { WatchConnection(); });
  }
}

KinectDevice::~KinectDevice() {
  // Counted from before it leaves the list, so that a termination signal in
  // between waits for it to be put away.
  ++g_powering_down;
  StopMotorPoller();
  UnregisterDevice(this);
  // Put away before the watcher is joined: a reconnect in progress then
  // stops at its next step rather than opening the sensor again first.
  PowerDown();
  StopWatching();
  if (watcher_.joinable()) {
    watcher_.join();
  }
  // The camera threads stop before the listener goes away.
  camera_.reset();
  --g_powering_down;
}

void KinectDevice::StopWatching() {
  // The watcher lets go of the lock while it waits and while it reopens the
  // sensor; a moment is enough.
  std::unique_lock<std::mutex> lock(watcher_mutex_, std::defer_lock);
  const bool locked = power::LockWithin(lock, kPowerDownLockTimeout);
  watching_ = false;
  if (locked) {
    lock.unlock();
  }
  watcher_wake_.notify_all();
}

void KinectDevice::ShowPowerLed() {
  if (powered_down_.entered()) {
    return;
  }
  if (!SetLed(hid::kinect::UsbAudio::Led(power::LedFor(power::Power::kOn))) &&
      (audio_ || detroit_)) {
    XELOGW("Kinect: cannot turn the LED green");
  }
}

void KinectDevice::PowerDown() {
  if (is_recording_ || !powered_down_.Enter()) {
    return;
  }
  ++g_powering_down;
  StopWatching();
  // The audio device takes one command at a time, and the watcher swaps the
  // 1414's motor under this lock.
  std::unique_lock<std::mutex> audio_lock(audio_mutex_, std::defer_lock);
  const bool audio_locked = power::LockWithin(audio_lock, kPowerDownLockTimeout);
  if (!audio_locked && (audio_ || detroit_)) {
    XELOGW("Kinect: the audio device is busy; leaving its motor and LED");
  }
  const auto off = hid::kinect::UsbAudio::Led(power::LedFor(power::Power::kOff));
  for (const power::Step step : power::kPowerDownSteps) {
    switch (step) {
      case power::Step::kStopCamera:
        if (camera_) {
          // Not while the watcher opens it again: after that, so it stays off.
          std::unique_lock<std::mutex> camera_lock(camera_mutex_,
                                                   std::defer_lock);
          power::LockWithin(camera_lock, kCameraReconnectTimeout);
          camera_->Stop();
        }
        break;
      case power::Step::kStopMicrophones:
        if (audio_locked && audio_) {
          audio_->StopMicrophones();
        }
        break;
      case power::Step::kStopMotor:
        if (audio_locked && detroit_) {
          detroit_->StopMovement();
        } else if (audio_locked && audio_) {
          audio_->StopMovement();
        }
        break;
      case power::Step::kLedOff:
        if (audio_locked && detroit_) {
          detroit_->SetLed(off);
        } else if (audio_locked && audio_) {
          audio_->SetLed(off);
        }
        break;
      case power::Step::kReleaseInterfaces:
        if (audio_locked && audio_) {
          audio_->ReleaseInterfaces();
        }
        break;
    }
  }
  XELOGI("Kinect: sensor put away (streams stopped, LED off)");
  --g_powering_down;
}

// A sensor that loses power or its cable leaves the bus whole (its hub, the
// camera and the audio device) and comes back a few seconds later with new
// device numbers and the audio device in its bootloader. Titles see it as
// not connected meanwhile, as on the console.
void KinectDevice::WatchConnection() {
  constexpr auto kInterval = std::chrono::seconds(1);
  // A sensor that is on the bus but won't reconnect is retried with a growing
  // wait (1 s up to 30 s), since each attempt opens the device again and logs
  // its own failures.
  constexpr int kMaxBackoffSteps = 5;
  int failed_attempts = 0;
  std::unique_lock<std::mutex> lock(watcher_mutex_);
  while (watching_) {
    watcher_wake_.wait_for(lock,
                           kInterval * (1 << std::min(failed_attempts,
                                                      kMaxBackoffSteps)));
    if (!watching_) {
      break;
    }
    // Right after the audio firmware is uploaded the sensor takes the LED
    // command and still shows the LED off while the title streams; the same
    // command sent later turns it green. So it is sent again after the first
    // camera frame.
    if (!disconnected_ && led_resend_pending_.exchange(false)) {
      lock.unlock();
      ShowPowerLed();
      lock.lock();
      continue;
    }
    const bool lost = (camera_ && !camera_->connected()) ||
                      (audio_ && !audio_->connected()) ||
                      (detroit_ && !detroit_->connected());
    if ((!lost && !disconnected_) || powered_down_.entered()) {
      continue;
    }
    if (!disconnected_.exchange(true)) {
      XELOGW("Kinect: the sensor left the USB bus; waiting for it to come back");
    }
    // Its camera shows up last, once the whole sensor is back.
    lock.unlock();
    const bool present = !hid::kinect::ReadSerialNumber().empty();
    const bool back = present && Reconnect();
    lock.lock();
    if (back) {
      disconnected_ = false;
      failed_attempts = 0;
      streaming_ = false;
      led_resend_pending_ = false;
      XELOGI("Kinect: the sensor is back");
      // It comes back blinking, as any sensor nobody set up.
      ShowPowerLed();
    } else if (present) {
      // On the bus but not usable yet: back off after the first failure.
      if (failed_attempts++ == 0) {
        XELOGW(
            "Kinect: the sensor is on the USB bus but reconnecting failed; "
            "retrying with a longer wait each time");
      }
    }
  }
}

bool KinectDevice::Reconnect() {
  if (audio_) {
    std::lock_guard<std::mutex> lock(audio_mutex_);
    // Put away meanwhile: it stays off.
    if (powered_down_.entered()) {
      return false;
    }
    if (!audio_firmware_.empty() &&
        !hid::kinect::LoadAudioFirmware(audio_firmware_)) {
      return false;
    }
    if (!audio_->Reconnect()) {
      return false;
    }
  }
  if (audio_ && !cvars::kinect_audio_calibration_path.empty()) {
    SendAudioCalibration();
  }
  // The 1414's motor comes back with a new device number: open it again.
  if (detroit_) {
    auto motor = hid::kinect::UsbMotor::OpenDetroit();
    if (!motor) {
      return false;
    }
    std::lock_guard<std::mutex> lock(audio_mutex_);
    if (powered_down_.entered()) {
      return false;
    }
    detroit_ = std::move(motor);
  }
  if (!camera_) {
    return true;
  }
  std::lock_guard<std::mutex> lock(camera_mutex_);
  return !powered_down_.entered() && camera_->Reconnect();
}

void KinectDevice::SetFrameListener(std::function<void()> listener) {
  std::lock_guard<std::mutex> lock(listener_mutex_);
  frame_listener_ = std::move(listener);
}

void KinectDevice::OnFrame() {
  if (!streaming_.exchange(true)) {
    led_resend_pending_ = true;
    watcher_wake_.notify_all();
  }
  std::lock_guard<std::mutex> lock(listener_mutex_);
  if (frame_listener_) {
    frame_listener_();
  }
}

bool KinectDevice::SetTiltAngle(int32_t degrees) {
  std::lock_guard<std::mutex> lock(audio_mutex_);
  if (powered_down_.entered()) {
    return false;
  }
  if (detroit_) {
    return detroit_->SetTiltAngle(degrees);
  }
  return audio_ && audio_->SetTiltAngle(degrees);
}

bool KinectDevice::StopTilt() {
  std::lock_guard<std::mutex> lock(audio_mutex_);
  if (powered_down_.entered()) {
    return false;
  }
  if (detroit_) {
    return detroit_->StopMovement();
  }
  return audio_ && audio_->StopMovement();
}

namespace {
// The firmware's recent-event bit, set until a read hands it out once.
constexpr uint8_t kMotorEventBit = 0x4;
// How old a reading may be before a caller waits for a new one, and how often
// the poller reads while titles keep asking.
constexpr auto kMotorStateMaxAge = std::chrono::milliseconds(500);
constexpr auto kMotorPollInterval = std::chrono::milliseconds(33);
// The poller rests once nobody asked for this long.
constexpr auto kMotorPollIdle = std::chrono::seconds(2);
}  // namespace

bool KinectDevice::ReadMotorState(hid::kinect::UsbAudio::State& state) {
  const auto now = std::chrono::steady_clock::now();
  {
    std::lock_guard<std::mutex> lock(motor_mutex_);
    motor_wanted_time_ = now;
    if (motor_state_valid_ && now - motor_read_time_ < kMotorStateMaxAge) {
      state = motor_state_;
      motor_state_.flags &= ~kMotorEventBit;
      motor_wake_.notify_one();
      return true;
    }
  }
  hid::kinect::UsbAudio::State fresh;
  if (!ReadMotorStateNow(fresh)) {
    return false;
  }
  std::lock_guard<std::mutex> lock(motor_mutex_);
  // An event the poller kept and this caller hasn't been given yet.
  if (motor_state_valid_) {
    fresh.flags |= motor_state_.flags & kMotorEventBit;
  }
  state = fresh;
  fresh.flags &= ~kMotorEventBit;
  motor_state_ = fresh;
  motor_state_valid_ = true;
  motor_read_time_ = std::chrono::steady_clock::now();
  if (!motor_poller_.joinable() && !motor_poller_stop_) {
    motor_poller_ = std::thread([this]() { PollMotor(); });
  }
  motor_wake_.notify_one();
  return true;
}

void KinectDevice::PollMotor() {
  std::unique_lock<std::mutex> lock(motor_mutex_);
  while (!motor_poller_stop_) {
    if (std::chrono::steady_clock::now() - motor_wanted_time_ >
        kMotorPollIdle) {
      // Resting: the next ReadMotorState wakes it.
      motor_wake_.wait(lock);
      continue;
    }
    lock.unlock();
    hid::kinect::UsbAudio::State fresh;
    const bool ok = ReadMotorStateNow(fresh);
    lock.lock();
    if (ok) {
      // Keep an event nobody has been given yet.
      fresh.flags |= motor_state_.flags & kMotorEventBit;
      motor_state_ = fresh;
      motor_state_valid_ = true;
      motor_read_time_ = std::chrono::steady_clock::now();
    }
    motor_wake_.wait_for(lock, kMotorPollInterval,
                         [this]() { return motor_poller_stop_; });
  }
}

void KinectDevice::StopMotorPoller() {
  {
    std::lock_guard<std::mutex> lock(motor_mutex_);
    motor_poller_stop_ = true;
  }
  motor_wake_.notify_all();
  if (motor_poller_.joinable()) {
    motor_poller_.join();
  }
}

bool KinectDevice::ReadMotorStateNow(hid::kinect::UsbAudio::State& state) {
  std::lock_guard<std::mutex> lock(audio_mutex_);
  if (powered_down_.entered()) {
    return false;
  }
  if (detroit_) {
    return detroit_->ReadState(state);
  }
  return audio_ && audio_->ReadState(state);
}

bool KinectDevice::SetLed(hid::kinect::UsbAudio::Led led) {
  std::lock_guard<std::mutex> lock(audio_mutex_);
  if (powered_down_.entered()) {
    return false;
  }
  if (detroit_) {
    return detroit_->SetLed(led);
  }
  return audio_ && audio_->SetLed(led);
}

bool KinectDevice::SendAudioMessage(const std::vector<uint8_t>& message) {
  std::lock_guard<std::mutex> lock(audio_mutex_);
  if (powered_down_.entered()) {
    return false;
  }
  return audio_ && audio_->SendAudioMessage(message);
}

bool KinectDevice::SendAudioCalibration() {
  if (!audio_ || cvars::kinect_audio_calibration_path.empty()) {
    return false;
  }
  // One byte more than a calibration is read, so a larger file is refused
  // rather than cut short.
  std::vector<uint8_t> message;
  if (FILE* file = xe::filesystem::OpenFile(
          cvars::kinect_audio_calibration_path, "rb")) {
    message.resize(hid::kinect::UsbAudio::kAudioCalibrationBytes + 1);
    message.resize(std::fread(message.data(), 1, message.size(), file));
    std::fclose(file);
  }
  if (message.size() != hid::kinect::UsbAudio::kAudioCalibrationBytes ||
      xe::load<uint32_t>(message.data()) !=
          hid::kinect::UsbAudio::kAudioMessageMagic) {
    XELOGE("Kinect: {} isn't a Kinect microphone array calibration",
           xe::strip_pii(
               xe::path_to_utf8(cvars::kinect_audio_calibration_path)));
    return false;
  }
  const bool sent = SendAudioMessage(message);
  XELOGI("Kinect: microphone array calibration {}",
         sent ? "sent" : "refused");
  return sent;
}

bool KinectDevice::StartMicrophones(std::function<void()> on_window) {
  std::lock_guard<std::mutex> lock(audio_mutex_);
  if (powered_down_.entered()) {
    return false;
  }
  if (!audio_ || !audio_->StartMicrophones(std::move(on_window))) {
    return false;
  }
  // Starting the microphone streams can leave the LED as the firmware's
  // audio setup sets it: the watcher sets it green again.
  led_resend_pending_ = true;
  watcher_wake_.notify_all();
  return true;
}

void KinectDevice::StopMicrophones() {
  std::lock_guard<std::mutex> lock(audio_mutex_);
  if (audio_) {
    audio_->StopMicrophones();
  }
}

bool KinectDevice::ReadMicrophoneWindow(
    uint64_t& next, hid::kinect::UsbAudio::MicrophoneWindow& window) {
  // Windows are read from their own buffer, without a control transfer.
  return audio_ && audio_->ReadMicrophoneWindow(next, window);
}

const std::string& KinectDevice::serial_number() {
  // Read once: it takes control transfers.
  std::call_once(serial_once_, [this]() {
    if (camera_ && !is_recording_) {
      serial_number_ = hid::kinect::ReadSerialNumber();
    }
  });
  return serial_number_;
}

}  // namespace kinect
}  // namespace kernel
}  // namespace xe
