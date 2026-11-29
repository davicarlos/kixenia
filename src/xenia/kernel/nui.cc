/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/nui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>

#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/memory.h"
#include "xenia/emulator.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/kinect/kinect_audio.h"
#include "xenia/kernel/kinect/kinect_device.h"
#include "xenia/kernel/util/depth_field_calibration.h"
#include "xenia/kernel/xam/user_profile.h"
#include "xenia/kernel/xam/xam_nui.h"
#include "xenia/kernel/xam/xam_state.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_private.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {

NUIController::NUIController() {
  for (auto& enrollment : user_enrollments_) {
    enrollment = kNoEnrollment;
  }
}

NUIController::~NUIController() {
  StopTitleWork();
  if (audio_stuck_) {
    // Its thread still runs in it and reads the device: both stay.
    static_cast<void>(audio_.release());
    static_cast<void>(device_.release());
    return;
  }
  // The audio thread reads the device.
  audio_.reset();
  device_.reset();
}

void NUIController::StopTitleWork() {
  xboxkrnl::ShutdownCameraService();
  if (audio_ && !audio_stuck_ && !audio_->Stop()) {
    audio_stuck_ = true;
  }
  if (device_) {
    device_->PowerDown();
  }
}

// Opened on first use rather than at start, so that titles without Kinect
// support leave the sensor to the host.
kinect::KinectDevice* NUIController::device() {
  std::call_once(device_once_, [this]() {
    device_ = std::make_unique<kinect::KinectDevice>();
  });
  return device_.get();
}

kinect::KinectAudio* NUIController::audio() {
  std::call_once(audio_once_, [this]() {
    audio_ = std::make_unique<kinect::KinectAudio>(device());
  });
  return audio_.get();
}

// The retail flags in the user settings (XCONFIG_USER_RETAIL_FLAGS).
bool NUIController::NuiInitialized() {
  const uint32_t flags =
      KernelState::shared()->xconfig()->ReadSetting<uint32_t>(
          X_CONFIG_CATEGORY::XCONFIG_USER_CATEGORY, XCONFIG_USER_RETAIL_FLAGS);
  return (flags & X_RETAIL_FLAGS::KinectInitialized) &&
         !(flags & X_RETAIL_FLAGS::KinectDisabled);
}

bool NUIController::IsDeviceReady() {
  return NuiInitialized() && device()->camera_present() &&
         device()->connected();
}

void NUIController::InitializeTitle(uint64_t xam_version, uint64_t xtl_version,
                                    uint32_t flags) {
  nui_versions_[0] = xam_version;
  nui_versions_[1] = xtl_version;
  init_flags_ = flags;
  // The HUD starts with nobody engaged (0x816AD130).
  hud_enabled_ = !(flags & 0x80000000);
  engaged_tracking_id_ = 0;
  XELOGI("NUI: title runtime {:X}/{:X} with flags {:08X}, HUD {}",
         xam_version, xtl_version, flags, hud_enabled_ ? "on" : "off");
}

void NUIController::ShutdownTitle() {
  nui_versions_[0] = 0;
  nui_versions_[1] = 0;
  init_flags_ = 0;
  hud_enabled_ = false;
  engaged_tracking_id_ = 0;
  tilt_engine_ = 0;
  tilt_status_listener_ = 0;
  frame_observer_ = 0;
  identity_engine_ = 0;
}

uint32_t NUIController::NuiHudCheck(uint32_t tracking_id) {
  // A tracking ID of 0 keeps whoever is engaged.
  if (!IsDeviceReady()) {
    return X_ERROR_ACCESS_DENIED;
  }
  if (tracking_id) {
    engaged_tracking_id_ = tracking_id;
  }
  return X_ERROR_SUCCESS;
}

uint32_t NUIController::GetUserEnrollment(uint32_t user_index) const {
  if (user_index >= kUserCount) {
    return kNoEnrollment;
  }
  if (user_enrollments_[user_index] != kNoEnrollment) {
    return user_enrollments_[user_index];
  }
  if (user_unbound_[user_index]) {
    return kNoEnrollment;
  }
  // A profile Kinect ID knows from an earlier run: bound to a slot, and with
  // the face a title saved. A slot bound to a profile whose face was never
  // saved would make whoever the title puts in it that profile.
  const uint64_t xuid = UserXuid(user_index);
  if (xuid && xam::xeXamHasBiometricData(xuid)) {
    std::lock_guard<std::mutex> lock(enrollment_mutex_);
    LoadEnrollments();
    for (uint32_t slot = 0; slot < kEnrollmentSlots; ++slot) {
      if (enrollment_xuids_[slot] == xuid) {
        return slot;
      }
    }
  }
  return kNoEnrollment;
}

void NUIController::SetUserEnrollment(uint32_t user_index,
                                      uint32_t enrollment_index) {
  if (user_index < kUserCount) {
    user_enrollments_[user_index] = enrollment_index;
    if (enrollment_index != kNoEnrollment) {
      user_unbound_[user_index] = false;
    }
  }
}

void NUIController::UnbindUser(uint32_t user_index) {
  if (user_index < kUserCount) {
    user_enrollments_[user_index] = kNoEnrollment;
    user_unbound_[user_index] = true;
  }
}

// Kinect ID matches a skeleton to an enrollment; this is how xam turns that
// into the signed-in user it belongs to.
uint32_t NUIController::FindEnrolledUser(uint32_t enrollment_index) const {
  if (enrollment_index == kNoEnrollment) {
    return kUserCount;
  }
  for (uint32_t i = 0; i < kUserCount; ++i) {
    if (user_enrollments_[i] == enrollment_index) {
      return i;
    }
  }
  if (enrollment_index < kEnrollmentSlots) {
    uint64_t xuid;
    {
      std::lock_guard<std::mutex> lock(enrollment_mutex_);
      LoadEnrollments();
      xuid = enrollment_xuids_[enrollment_index];
    }
    for (uint32_t i = 0;
         xuid && xam::xeXamHasBiometricData(xuid) && i < kUserCount; ++i) {
      if (!user_unbound_[i] && UserXuid(i) == xuid) {
        return i;
      }
    }
  }
  return kUserCount;
}

uint64_t NUIController::UserXuid(uint32_t user_index) const {
  auto* xam_state = KernelState::shared()->xam_state();
  const auto* profile = xam_state ? xam_state->GetUserProfile(user_index)
                                  : nullptr;
  return profile ? profile->xuid() : 0;
}

namespace {
std::filesystem::path EnrollmentsPath() {
  return KernelState::shared()->emulator()->storage_root() / "nui" /
         "kinect_id_enrollments.bin";
}
}  // namespace

// Eight big-endian XUIDs, 0 for a free slot.
void NUIController::LoadEnrollments() const {
  if (enrollments_loaded_) {
    return;
  }
  enrollments_loaded_ = true;
  if (FILE* file = xe::filesystem::OpenFile(EnrollmentsPath(), "rb")) {
    uint8_t data[kEnrollmentSlots * 8];
    if (std::fread(data, 1, sizeof(data), file) == sizeof(data)) {
      for (uint32_t slot = 0; slot < kEnrollmentSlots; ++slot) {
        enrollment_xuids_[slot] = xe::load_and_swap<uint64_t>(data + slot * 8);
      }
    }
    std::fclose(file);
  }
}

void NUIController::SaveEnrollments() const {
  std::error_code error;
  std::filesystem::create_directories(EnrollmentsPath().parent_path(), error);
  if (FILE* file = xe::filesystem::OpenFile(EnrollmentsPath(), "wb")) {
    uint8_t data[kEnrollmentSlots * 8];
    for (uint32_t slot = 0; slot < kEnrollmentSlots; ++slot) {
      xe::store_and_swap<uint64_t>(data + slot * 8, enrollment_xuids_[slot]);
    }
    std::fwrite(data, 1, sizeof(data), file);
    std::fclose(file);
  }
}

uint64_t NUIController::GetEnrollmentXuid(uint32_t slot) {
  std::lock_guard<std::mutex> lock(enrollment_mutex_);
  LoadEnrollments();
  return slot < kEnrollmentSlots ? enrollment_xuids_[slot] : 0;
}

void NUIController::BindEnrollment(uint32_t slot, uint64_t xuid) {
  if (slot >= kEnrollmentSlots || !xuid) {
    return;
  }
  std::lock_guard<std::mutex> lock(enrollment_mutex_);
  LoadEnrollments();
  for (uint64_t& bound : enrollment_xuids_) {
    if (bound == xuid) {
      bound = 0;
    }
  }
  enrollment_xuids_[slot] = xuid;
  SaveEnrollments();
  XELOGI("Kinect ID: slot {} is now profile {:016X}", slot, xuid);
}

void NUIController::SetAnsweredSlot(uint32_t tracking_id, uint32_t slot) {
  std::lock_guard<std::mutex> lock(enrollment_mutex_);
  last_answered_player_ = tracking_id;
  for (AnsweredSlot& answered : answered_slots_) {
    if (answered.tracking_id == tracking_id) {
      answered.slot = slot;
      return;
    }
  }
  answered_slots_[next_answered_slot_] = {tracking_id, slot};
  next_answered_slot_ = (next_answered_slot_ + 1) % answered_slots_.size();
}

uint32_t NUIController::GetLastAnsweredPlayer() const {
  std::lock_guard<std::mutex> lock(enrollment_mutex_);
  return last_answered_player_;
}

uint32_t NUIController::GetAnsweredSlot(uint32_t tracking_id) const {
  std::lock_guard<std::mutex> lock(enrollment_mutex_);
  for (const AnsweredSlot& answered : answered_slots_) {
    if (tracking_id && answered.tracking_id == tracking_id) {
      return answered.slot;
    }
  }
  return kNoEnrollment;
}

void NUIController::SetPendingEnrollment(uint32_t tracking_id,
                                         uint32_t user_index) {
  std::lock_guard<std::mutex> lock(enrollment_mutex_);
  pending_tracking_id_ = tracking_id;
  pending_user_index_ = user_index;
}

bool NUIController::HasPendingEnrollment() const {
  std::lock_guard<std::mutex> lock(enrollment_mutex_);
  return pending_user_index_ < kUserCount;
}

bool NUIController::TakePendingEnrollment(uint32_t tracking_id,
                                          uint32_t& user_index) {
  std::lock_guard<std::mutex> lock(enrollment_mutex_);
  if (pending_user_index_ >= kUserCount ||
      (tracking_id && pending_tracking_id_ &&
       tracking_id != pending_tracking_id_)) {
    return false;
  }
  user_index = pending_user_index_;
  pending_user_index_ = kUserCount;
  pending_tracking_id_ = 0;
  return true;
}

NUIController::BiometricData NUIController::GetCachedBiometricData(
    uint64_t xuid) {
  std::lock_guard<std::mutex> lock(biometric_mutex_);
  auto it = biometric_cache_.find(xuid);
  return it != biometric_cache_.end() ? it->second : BiometricData();
}

void NUIController::SetCachedBiometricData(uint64_t xuid, BiometricData data) {
  std::lock_guard<std::mutex> lock(biometric_mutex_);
  biometric_cache_[xuid] = std::move(data);
}

bool NUIController::HasCachedBiometricData(uint64_t xuid) {
  std::lock_guard<std::mutex> lock(biometric_mutex_);
  return biometric_cache_.count(xuid) != 0;
}

uint64_t NUIController::GetSessionId() {
  // Fixed for the emulator's run; never 0.
  std::call_once(session_once_, [this]() {
    std::random_device random;
    do {
      session_id_ = (uint64_t(random()) << 32) | random();
    } while (!session_id_);
  });
  return session_id_;
}

bool NUIController::SetElevationAngle(int32_t degrees) {
  std::lock_guard<std::mutex> lock(motor_mutex_);
  elevation_angle_ = std::clamp(degrees, kElevationMinimum, kElevationMaximum);
  const bool moved = device()->SetTiltAngle(elevation_angle_);
  XELOGI("NUI: tilt to {} degrees{}", elevation_angle_.load(),
         moved ? "" : " (no motor)");
  return moved;
}

bool NUIController::StopElevation() {
  std::lock_guard<std::mutex> lock(motor_mutex_);
  return device()->StopTilt();
}

NUIController::RememberedFloor NUIController::GetRememberedFloor() const {
  std::lock_guard<std::mutex> lock(floor_mutex_);
  return remembered_floor_;
}

void NUIController::SetRememberedFloor(const std::array<float, 4>& plane,
                                       const std::array<float, 3>& gravity,
                                       bool reset) {
  std::lock_guard<std::mutex> lock(floor_mutex_);
  remembered_floor_.plane = plane;
  remembered_floor_.gravity = gravity;
  if (reset) {
    remembered_floor_.invalid = false;
  }
}

void NUIController::ForgetFloor() {
  std::lock_guard<std::mutex> lock(floor_mutex_);
  remembered_floor_ = {};
  remembered_floor_.invalid = true;
}

namespace {
// One file for every title, in the storage root.
std::filesystem::path DepthCalibrationPath() {
  return KernelState::shared()->emulator()->storage_root() /
         "kinect_depth_calibration.bin";
}
}  // namespace

bool NUIController::ReadDepthCalibration(
    std::array<uint8_t, kDepthCalibrationBytes>& data) {
  if (FILE* file = xe::filesystem::OpenFile(DepthCalibrationPath(), "rb")) {
    const bool read =
        std::fread(data.data(), 1, data.size(), file) == data.size();
    std::fclose(file);
    if (read) {
      return true;
    }
  }
  // The file 0x3E00 in a live sensor's flash (0x816F9990).
  if (device()->camera_present() && device()->camera()) {
    const auto& calibration = device()->camera()->calibration();
    if (calibration.has_field_calibration) {
      static_assert(sizeof(calibration.field_calibration) == kDepthCalibrationBytes);
      std::memcpy(data.data(), calibration.field_calibration.data(),
                  data.size());
      return true;
    }
  }
  return false;
}

bool NUIController::WriteDepthCalibration(
    const std::array<uint8_t, kDepthCalibrationBytes>& data) {
  const auto stored = util::StoredDepthFieldCalibration(data);
  FILE* file = xe::filesystem::OpenFile(DepthCalibrationPath(), "wb");
  if (!file) {
    return false;
  }
  const bool written =
      std::fwrite(stored.data(), 1, stored.size(), file) == stored.size();
  std::fclose(file);
  if (written) {
    // The Store reloads and applies it (0x816F9B0C).
    ApplyDepthCalibration(stored);
  }
  return written;
}

void NUIController::ApplyDepthCalibration(
    const std::array<uint8_t, kDepthCalibrationBytes>& data) {
  std::lock_guard<std::mutex> lock(depth_calibration_mutex_);
  applied_depth_calibration_ = util::AppliedDepthFieldCalibration(data);
  depth_calibration_applied_ = true;
}

std::array<uint8_t, NUIController::kDepthCalibrationBytes>
NUIController::GetLoadedDepthCalibrationBytes() {
  {
    std::lock_guard<std::mutex> lock(depth_calibration_mutex_);
    if (depth_calibration_applied_) {
      return applied_depth_calibration_;
    }
  }
  // 0x817FCA90: the stored calibration, or 1 and 0 without one.
  std::array<uint8_t, kDepthCalibrationBytes> data;
  if (!ReadDepthCalibration(data)) {
    data = util::DefaultDepthFieldCalibration();
  }
  ApplyDepthCalibration(data);
  std::lock_guard<std::mutex> lock(depth_calibration_mutex_);
  return applied_depth_calibration_;
}

std::array<uint32_t, 2> NUIController::GetLoadedDepthCalibration() {
  // The scale A at +0 and the offset B at +4, big-endian floats.
  const auto data = GetLoadedDepthCalibrationBytes();
  return {xe::load_and_swap<uint32_t>(data.data()),
          xe::load_and_swap<uint32_t>(data.data() + 4)};
}

NuiSkeletonSnapshot NUIController::GetSkeletonSnapshot() const {
  std::lock_guard<std::mutex> lock(snapshot_mutex_);
  return snapshot_;
}

void NUIController::SetSkeletonSnapshot(const NuiSkeletonSnapshot& snapshot) {
  std::lock_guard<std::mutex> lock(snapshot_mutex_);
  snapshot_ = snapshot;
}

}  // namespace kernel
}  // namespace xe
