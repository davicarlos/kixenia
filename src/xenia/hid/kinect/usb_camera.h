/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_HID_KINECT_USB_CAMERA_H_
#define XENIA_HID_KINECT_USB_CAMERA_H_

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace xe {
namespace hid {
namespace kinect {

// Calibration stored in the camera.
struct UsbCameraCalibration {
  // Registration record: 29 little-endian 32-bit words.
  std::array<uint8_t, 116> registration = {};
  float dcmos_emitter_distance = 0.0f;
  float dcmos_rcmos_distance = 0.0f;
  float reference_distance = 0.0f;
  float reference_pixel_size = 0.0f;
  uint16_t const_shift = 0;
  // The sensor's own depth correction, mm' = (mm - offset) / scale: algorithm
  // parameter 0xC0, which the console's kernel reads right after const_shift
  // (17559, 0x801520AC and 0x80151D5C). 1 and 0 when it can't be read.
  float depth_scale = 1.0f;
  float depth_offset = 0.0f;
  // The console's depth field calibration kept in the sensor's flash (file
  // at flash offset 0x3E00, data from its byte 8): the 48 bytes
  // XamNuiGetDepthCalibration returns (0x816F9990), scale and offset as
  // big-endian floats first. Empty when the sensor has none.
  bool has_field_calibration = false;
  std::array<uint8_t, 48> field_calibration = {};
  // GM 0x00's reply data (after the status), zero-padded: the firmware
  // version PsCam code 13 reports (17559, 0x80151BF0). Empty when unread.
  bool has_firmware_version = false;
  std::array<uint8_t, 18> firmware_version = {};
  // GM 0x80's u16 at data +4: the color sensor's register set, 2 or 4
  // (0x80151C5C); 0 when unread.
  uint16_t color_implementation = 0;
};

// What the packet parser counted for each stream (kernel 17559's ctx+4916
// to +4924 and +4956 to +4964), and for both (+4984, +4988, +4996).
struct UsbCameraPacketStats {
  uint32_t depth_starts = 0, depth_middles = 0, depth_ends = 0;
  uint32_t color_starts = 0, color_middles = 0, color_ends = 0;
  uint32_t out_of_sync = 0, overflows = 0, restarts = 0;
};

// A Kinect for Xbox 360 camera streaming 640x480 11-bit packed depth and
// 640x480 Bayer color at 30 fps.
class UsbCamera {
 public:
  static constexpr size_t kDepthFrameBytes = 640 * 480 * 11 / 8;
  static constexpr size_t kColorFrameBytes = 640 * 480;

  virtual ~UsbCamera() = default;

  // Returns nullptr when no camera is found or it cannot be opened.
  // `on_frame` is called from a camera thread whenever a new frame is ready.
  static std::unique_ptr<UsbCamera> Open(bool use_usbdk,
                                         std::function<void()> on_frame);

  // Plays a recording made with xenia-kinect-camera-test --record_dir instead
  // of a live camera, looping it at 30 fps, so that a title's tracking can be
  // worked on without anyone in front of a sensor. Returns nullptr when the
  // directory holds no recording.
  static std::unique_ptr<UsbCamera> OpenRecording(
      const std::filesystem::path& directory, std::function<void()> on_frame);

  virtual const UsbCameraCalibration& calibration() const = 0;

  // False once the camera went away from the bus (unplugged, or the sensor
  // lost power) until Reconnect brings it back.
  virtual bool connected() const { return true; }
  // Opens the camera again and restarts both streams, keeping this object
  // and its frame listener. False while it isn't back yet.
  virtual bool Reconnect() { return true; }
  // Stops both streams (the depth projector with them) and hands the camera
  // back to the host, as when the title that used it ends. Frames already
  // copied stay; nothing new arrives until Reconnect.
  virtual void Stop() {}

  // The focal length of the depth camera in pixels at 640x480, from the
  // zero plane the sensor stores: a pixel at the reference distance covers
  // reference_pixel_size on each side of the optical axis. The Kinect's
  // nominal value is 571.26.
  float DepthFocalLength() const {
    const auto& c = calibration();
    return c.reference_pixel_size > 0.0f
               ? c.reference_distance / (2.0f * c.reference_pixel_size)
               : 571.26f;
  }

  // Reads one of the camera firmware's parameters (command GET_PARAM): the
  // registers the streams are set up with (0x05 color, 0x06 depth, 0x12
  // depth format...) and the sensor's own properties above 2000, such as the
  // fan (0x838). False without a live camera or when the firmware answers an
  // error; the firmware answers 0 for an id it doesn't know.
  virtual bool ReadParameter(uint16_t id, uint16_t& value) {
    static_cast<void>(id);
    static_cast<void>(value);
    return false;
  }

  // Streams color as the console's color mode asks (PsCam codes 1 and 27):
  // 1 Bayer at 30 fps, 3 YUV 4:2:2 at 15 fps, anything else no color. False
  // when the camera can't, which keeps streaming Bayer.
  virtual bool SetColorMode(uint32_t mode) {
    return mode == 1;
  }
  // The mode the color frames are in.
  virtual uint32_t color_mode() const { return 1; }

  // The packet parser's counts since the camera opened; zeros when there is
  // no parser (a recording).
  virtual UsbCameraPacketStats packet_stats() const { return {}; }

  // Copies the newest complete frame if it is newer than `after`. Returns the
  // frame's sequence number, or 0 when there is no newer frame.
  virtual uint32_t CopyDepthFrame(uint32_t after,
                                  std::vector<uint8_t>& packed_depth) = 0;
  virtual uint32_t CopyColorFrame(uint32_t after,
                                  std::vector<uint8_t>& bayer) = 0;
};

// The connected camera's USB serial number, empty when there's no camera.
std::string ReadSerialNumber();

// A recording directory holds calibration.bin and, for each frame N,
// depth_NNNNN.bin (packed 11-bit depth) and color_NNNNN.bin (Bayer color).
bool WriteRecordingCalibration(const std::filesystem::path& directory,
                               const UsbCameraCalibration& calibration);
bool WriteRecordingFrame(const std::filesystem::path& directory,
                         uint32_t index, const std::vector<uint8_t>& packed_depth,
                         const std::vector<uint8_t>& bayer);

}  // namespace kinect
}  // namespace hid
}  // namespace xe

#endif  // XENIA_HID_KINECT_USB_CAMERA_H_
