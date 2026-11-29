/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_NUI_H_
#define XENIA_KERNEL_NUI_H_

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "xenia/base/byte_order.h"

namespace xe {
namespace kernel {

namespace kinect {
class KinectAudio;
class KinectDevice;
}  // namespace kinect

// The latest skeleton frame a title published (XamApp 0x2B002), for the
// emulator's Kinect Tuner.
struct NuiSkeletonSnapshot {
  static constexpr uint32_t kSkeletonCount = 6;
  static constexpr uint32_t kJointCount = 20;
  enum class TrackingState : uint32_t {
    kNotTracked = 0,
    kPositionOnly = 1,
    kTracked = 2,
  };
  struct Skeleton {
    TrackingState state = TrackingState::kNotTracked;
    uint32_t tracking_id = 0;
    std::array<float, 3> position = {};
    std::array<std::array<float, 3>, kJointCount> joints = {};
    std::array<uint32_t, kJointCount> joint_states = {};
  };
  uint64_t frame_number = 0;
  std::array<float, 4> floor_plane = {};
  std::array<Skeleton, kSkeletonCount> skeletons;
};

// What xam keeps for the Kinect: the title's NUI runtime registers itself and
// its engines with it through XamApp messages (0x2B0xx, 0x2C0xx, 0x2A0xx), the
// system HUD watches the frames it publishes, and the sensor sits behind it.
class NUIController {
 public:
  NUIController();
  ~NUIController();

  // The sensor, opened on first use, and its microphones as titles read them.
  kinect::KinectDevice* device();
  kinect::KinectAudio* audio();

  // Ends the title's use of the sensor before its threads are terminated:
  // the camera and audio workers stop running its code and the sensor is put
  // away. Run with no kernel lock held (their threads' exit takes the global
  // critical region). Again at kernel teardown, where it does nothing left.
  void StopTitleWork();
  // Whether the console has a Kinect set up and switched on: the
  // KinectInitialized retail flag, without KinectDisabled.
  bool NuiInitialized();
  // Whether a sensor is there to use (NuiInitialized and connected).
  bool IsDeviceReady();

  // XamApp 0x2B003 (title initialize) and 0x2B004 (title shutdown), version 5
  // of the runtime: its xam and XTL versions and its flags. Bit 31 of the
  // flags leaves the system HUD off.
  static constexpr uint64_t kRuntimeVersion = 5;
  void InitializeTitle(uint64_t xam_version, uint64_t xtl_version,
                       uint32_t flags);
  void ShutdownTitle();
  uint32_t GetInitFlags() const { return init_flags_; }
  uint64_t GetNUIVersion(uint32_t index) const {
    return index < 2 ? nui_versions_[index].load() : 0;
  }
  // XamNuiHudIsEnabled: the HUD exists while a title runs with it.
  bool IsHudEnabled() const { return hud_enabled_; }

  // The player the system HUD engaged (hud+0x118 on the console).
  uint32_t GetEngagedTrackingId() const { return engaged_tracking_id_; }
  void SetEngagedTrackingId(uint32_t tracking_id) {
    engaged_tracking_id_ = tracking_id;
  }
  // The checks the system's Kinect screens make first (0x816C1808): the HUD
  // and a sensor, and the tracking ID becomes the engaged player.
  uint32_t NuiHudCheck(uint32_t tracking_id);

  // Callbacks the title registers. The tilt engine (0x2B007) receives the
  // system's tilt requests; the status listener (0x2B00D) receives the tilt
  // engine's reports; the frame observer (0x2B00E) gets each skeleton frame
  // before the HUD; the identity engine (0x2C009) answers Kinect ID requests.
  uint32_t tilt_engine() const { return tilt_engine_; }
  void set_tilt_engine(uint32_t callback) { tilt_engine_ = callback; }
  uint32_t tilt_status_listener() const { return tilt_status_listener_; }
  void set_tilt_status_listener(uint32_t callback) {
    tilt_status_listener_ = callback;
  }
  uint32_t frame_observer() const { return frame_observer_; }
  void set_frame_observer(uint32_t callback) { frame_observer_ = callback; }
  uint32_t identity_engine() const { return identity_engine_; }
  void set_identity_engine(uint32_t callback) { identity_engine_ = callback; }

  // Users and their Kinect ID enrollments (xam's user table, +0x30 bound and
  // +0x34 the enrollment index).
  static constexpr uint32_t kUserCount = 4;
  static constexpr uint32_t kNoEnrollment = 0xFFFFFFFE;
  uint32_t GetUserEnrollment(uint32_t user_index) const;
  void SetUserEnrollment(uint32_t user_index, uint32_t enrollment_index);
  // The user bound to an enrollment, or kUserCount.
  uint32_t FindEnrolledUser(uint32_t enrollment_index) const;
  // XamUserNuiUnbind (xam 17559, 0x816DAE88 -> 0x816D8F50): the user stays
  // unbound until bound again.
  void UnbindUser(uint32_t user_index);

  // Kinect ID's eight enrollment slots: the title's identity runtime keeps
  // the faces, and the system which profile each slot is. Kept in the
  // storage root from run to run, as the console keeps them.
  static constexpr uint32_t kEnrollmentSlots = 8;
  uint64_t GetEnrollmentXuid(uint32_t slot);
  // Binds the slot to the profile, taking it from any slot it had before.
  void BindEnrollment(uint32_t slot, uint64_t xuid);
  // The slot the system last told the title a tracked player is (0x2C00D).
  void SetAnsweredSlot(uint32_t tracking_id, uint32_t slot);
  uint32_t GetAnsweredSlot(uint32_t tracking_id) const;
  // The player the title last asked about, or 0.
  uint32_t GetLastAnsweredPlayer() const;
  // The enrollment the system asked the title for (0x2C006) and the user it
  // is for, until the title answers (0x2C003).
  void SetPendingEnrollment(uint32_t tracking_id, uint32_t user_index);
  bool TakePendingEnrollment(uint32_t tracking_id, uint32_t& user_index);
  bool HasPendingEnrollment() const;

  // The Kinect ID data titles hand xam for a profile (0x2A007) and read back
  // (0x2A008): {version, data}. kBiometricNone is a profile without any.
  static constexpr uint32_t kBiometricNone = 0x80000000;
  struct BiometricData {
    uint32_t version = kBiometricNone;
    std::vector<uint8_t> data;
  };
  BiometricData GetCachedBiometricData(uint64_t xuid);
  void SetCachedBiometricData(uint64_t xuid, BiometricData data);

  bool HasCachedBiometricData(uint64_t xuid);

  // Whose the system's HUD and Guide are (XamHudSetUserIndex), 0xFF for
  // nobody's.
  static constexpr uint32_t kNoHudUser = 0xFF;
  uint32_t GetHudUserIndex() const { return hud_user_index_; }
  void SetHudUserIndex(uint32_t user_index) { hud_user_index_ = user_index; }

  // XamNuiIdentityGetSessionId: random, made on first use.
  uint64_t GetSessionId();

  // The camera's tilt in degrees as the system sets it, after the calibration
  // offset; without a motor, where it would be.
  static constexpr int32_t kElevationMinimum = -27;
  static constexpr int32_t kElevationMaximum = 27;
  int32_t GetElevationAngle() const { return elevation_angle_; }
  // Moves the motor; false without one.
  bool SetElevationAngle(int32_t degrees);
  bool StopElevation();
  // The floor plane the title found last (XamNuiCameraRememberFloor), with
  // the direction of gravity when it did; XamNuiCameraTiltGetStatus hands
  // both back. A motor event forgets them and marks the floor invalid until
  // a title remembers one with reset set.
  struct RememberedFloor {
    std::array<float, 4> plane = {};
    std::array<float, 3> gravity = {};
    bool invalid = false;
  };
  RememberedFloor GetRememberedFloor() const;
  void SetRememberedFloor(const std::array<float, 4>& plane,
                          const std::array<float, 3>& gravity, bool reset);
  void ForgetFloor();
  // Flags titles set on the tilt controller (XamNuiCameraSetFlags).
  uint32_t GetCameraFlags() const { return camera_flags_; }
  void SetCameraFlags(uint32_t flags) { camera_flags_ = flags; }

  // The depth field calibration (0x30 bytes, scale and offset first). The
  // console keeps it in a file in the sensor's flash; here it is read from
  // the storage root when a title stored one, else from a live sensor's
  // flash, and stored only in the storage root.
  static constexpr size_t kDepthCalibrationBytes = 0x30;
  bool ReadDepthCalibration(std::array<uint8_t, kDepthCalibrationBytes>& data);
  // XamNuiStoreDepthCalibration: keeps the scale and offset and applies them.
  bool WriteDepthCalibration(
      const std::array<uint8_t, kDepthCalibrationBytes>& data);
  // PsCam code 40: what the sensor's depth runs with from now on.
  void ApplyDepthCalibration(
      const std::array<uint8_t, kDepthCalibrationBytes>& data);
  // PsCam code 44: the calibration applied last, loading the stored one (or
  // 1 and 0) first as the xam does when the sensor comes up.
  std::array<uint8_t, kDepthCalibrationBytes> GetLoadedDepthCalibrationBytes();
  std::array<uint32_t, 2> GetLoadedDepthCalibration();

  NuiSkeletonSnapshot GetSkeletonSnapshot() const;
  void SetSkeletonSnapshot(const NuiSkeletonSnapshot& snapshot);

 private:
  std::once_flag device_once_;
  std::unique_ptr<kinect::KinectDevice> device_;
  std::once_flag audio_once_;
  std::unique_ptr<kinect::KinectAudio> audio_;
  // The audio thread didn't leave the title's code in time: it still uses
  // audio_, which is then leaked rather than freed under it.
  bool audio_stuck_ = false;

  std::atomic<uint32_t> init_flags_ = 0;
  std::array<std::atomic<uint64_t>, 2> nui_versions_ = {};
  std::atomic<bool> hud_enabled_ = false;
  std::atomic<uint32_t> engaged_tracking_id_ = 0;

  std::atomic<uint32_t> tilt_engine_ = 0;
  std::atomic<uint32_t> tilt_status_listener_ = 0;
  std::atomic<uint32_t> frame_observer_ = 0;
  std::atomic<uint32_t> identity_engine_ = 0;

  std::array<std::atomic<uint32_t>, kUserCount> user_enrollments_;
  // Set by an explicit unbind, cleared by the next bind: an unbound user is
  // not found again through a binding saved by an earlier run.
  std::array<std::atomic<bool>, kUserCount> user_unbound_ = {};

  void LoadEnrollments() const;
  void SaveEnrollments() const;
  uint64_t UserXuid(uint32_t user_index) const;
  mutable std::mutex enrollment_mutex_;
  mutable bool enrollments_loaded_ = false;
  mutable std::array<uint64_t, kEnrollmentSlots> enrollment_xuids_ = {};
  struct AnsweredSlot {
    uint32_t tracking_id = 0;
    uint32_t slot = 0;
  };
  std::array<AnsweredSlot, 8> answered_slots_ = {};
  uint32_t next_answered_slot_ = 0;
  uint32_t last_answered_player_ = 0;
  uint32_t pending_tracking_id_ = 0;
  uint32_t pending_user_index_ = kUserCount;

  std::mutex biometric_mutex_;
  std::unordered_map<uint64_t, BiometricData> biometric_cache_;

  std::atomic<uint32_t> hud_user_index_ = kNoHudUser;

  std::once_flag session_once_;
  uint64_t session_id_ = 0;

  std::mutex motor_mutex_;
  std::atomic<int32_t> elevation_angle_ = 0;
  std::atomic<uint32_t> camera_flags_ = 0;
  mutable std::mutex floor_mutex_;
  RememberedFloor remembered_floor_;

  mutable std::mutex snapshot_mutex_;
  std::mutex depth_calibration_mutex_;
  bool depth_calibration_applied_ = false;
  std::array<uint8_t, kDepthCalibrationBytes> applied_depth_calibration_ = {};
  NuiSkeletonSnapshot snapshot_;
};

}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_NUI_H_
