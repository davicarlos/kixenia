/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

// Kinect v1 camera over libusb. The protocol follows libfreenect
// (src/flags.c, src/cameras.c, Apache-2.0).
//
// Windows: UsbDk detaches the camera from its Windows driver only while it's
// open, WinUSB needs the camera bound to it.
// Linux: usbfs, with the kernel's gspca_kinect driver detached from the
// camera interface while it's open and reattached on release. The device node
// must be writable by the user (a udev rule for 045e:02ae).

#include "xenia/hid/kinect/usb_camera.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "xenia/base/logging.h"
#include "xenia/base/mutex.h"
#include "xenia/base/platform.h"
#include "xenia/base/threading.h"
#include "xenia/kernel/util/kinect_models.h"
#include "xenia/kernel/util/kinect_register_lists.h"
#include "xenia/kernel/util/kinect_startup.h"
#include "xenia/kernel/util/kinect_stream_parser.h"

#include "third_party/libusb/libusb/libusb.h"

namespace xe {
namespace hid {
namespace kinect {

namespace {

namespace kinect_startup = kernel::util::kinect_startup;

class UsbCameraLibusb;

void CloseOpenCameras();
void UnregisterOpenCamera(UsbCameraLibusb* camera);

constexpr uint16_t kVendorId = 0x045E;
constexpr unsigned char kColorEndpoint = 0x81;
constexpr unsigned char kDepthEndpoint = 0x82;
constexpr int kTransfersPerStream = 8;
constexpr int kPacketsPerTransfer = 32;
constexpr uint32_t kMaxTransferWarnings = 8;
constexpr uint8_t kVendorRequestIn =
    LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_VENDOR;
constexpr uint8_t kVendorRequestOut =
    LIBUSB_ENDPOINT_OUT | LIBUSB_REQUEST_TYPE_VENDOR;
// Host-side limits for USB requests, replies and closing.
constexpr unsigned int kControlTimeoutMs = 1000;
constexpr auto kReplyTimeout = std::chrono::seconds(2);
constexpr auto kCloseTimeout = std::chrono::seconds(2);
constexpr auto kReplyPollInterval = std::chrono::milliseconds(1);
constexpr auto kCloseWaitInterval = std::chrono::milliseconds(10);
constexpr long kEventTimeoutUs = 50000;
// How long to wait for the sensor to say it is ready (GM 0x8D); the console
// waits without a limit.
constexpr auto kReadyTimeout = std::chrono::seconds(10);

// Command and reply buffers are bounded by the control transfer sizes.
constexpr size_t kMaxCommandBytes = 0x400;
constexpr size_t kMaxReplyBytes = 0x200;
// Stale replies are read until the camera has none left, up to this many.
constexpr int kMaxDrainedReplies = 16;
constexpr unsigned int kDrainTimeoutMs = 100;

// Replies from the camera start with 'R', 'B'; commands sent to it with
// 'G', 'M'.
constexpr uint8_t kCameraMagic[2] = {'R', 'B'};
constexpr uint8_t kHostMagic[2] = {'G', 'M'};

// Camera commands.
constexpr uint16_t kCommandReadRegister = 0x02;
constexpr uint16_t kCommandWriteRegister = 0x03;
constexpr uint16_t kCommandReadFixedParameters = 0x04;
constexpr uint16_t kCommandReadAlgorithmParameters = 0x16;
// The flash file protocol (xam 17559 at 0x81983FA0 and 0x819840D8): the file
// list from an index, 22-byte entries, and a file's contents from a word
// offset, at most 502 bytes a reply.
constexpr uint16_t kCommandDownloadFile = 0x10;
constexpr uint16_t kCommandFileList = 0x13;
constexpr size_t kFileEntryBytes = 22;
constexpr uint32_t kFieldCalibrationFlashOffset = 0x3E00;
constexpr size_t kFieldCalibrationFileBytes = 56;
constexpr size_t kFieldCalibrationDataOffset = 8;
// Zero plane values in the fixed parameters: four floats.
constexpr size_t kZeroPlaneOffset = 94;

// Opens the first Kinect camera (02AE first, then 02BF), logging why it can't
// be opened; |product_id| gets the one opened.
libusb_device_handle* OpenDevice(libusb_context* context,
                                 uint16_t* product_id = nullptr) {
  libusb_device** devices;
  const ssize_t count = libusb_get_device_list(context, &devices);
  if (count < 0) {
    XELOGW("Kinect: cannot list USB devices ({})",
           libusb_error_name(static_cast<int>(count)));
    return nullptr;
  }
  libusb_device_handle* handle = nullptr;
  bool found = false;
  for (const uint16_t wanted : {kernel::util::kinect_models::kCameraPid,
                                kernel::util::kinect_models::kCameraAltPid}) {
  for (ssize_t i = 0; i < count && !handle; ++i) {
    libusb_device_descriptor descriptor;
    if (libusb_get_device_descriptor(devices[i], &descriptor) < 0 ||
        descriptor.idVendor != kVendorId || descriptor.idProduct != wanted) {
      continue;
    }
    found = true;
    const int result = libusb_open(devices[i], &handle);
    if (result >= 0 && product_id) {
      *product_id = wanted;
    }
    if (result < 0) {
      XELOGW("Kinect: cannot open USB device {:04X} ({})", wanted,
             libusb_error_name(result));
      if (result == LIBUSB_ERROR_ACCESS) {
        XELOGW(
            "Kinect: the USB device node is not writable; on Linux add a udev "
            "rule such as 'SUBSYSTEM==\"usb\", ATTR{{idVendor}}==\"045e\", "
            "MODE=\"0666\"' and replug the sensor");
      }
      handle = nullptr;
    }
  }
  }
  libusb_free_device_list(devices, 1);
  if (!found) {
    XELOGW("Kinect: camera (USB 045E:02AE or 02BF) not found");
  }
  return handle;
}

#pragma pack(push, 1)
struct CommandHeader {
  uint8_t magic[2];
  uint16_t length;
  uint16_t command;
  uint16_t tag;
};
static_assert(sizeof(CommandHeader) == 8);

#pragma pack(pop)

// Assembles frames from isochronous packets of one stream, with the console's
// parser (kernel 17559, 0x8014F488).
class FrameAssembler {
 public:
  FrameAssembler(const char* name, size_t frame_bytes,
                 const std::function<void()>* on_frame)
      : name_(name), on_frame_(on_frame) {
    parser_.emplace(frame_bytes);
  }

  // Frames of another size from now on (the color mode changed); the frame
  // kept so far is dropped.
  void Reconfigure(size_t frame_bytes) {
    std::lock_guard<xe_mutex> parser_lock(parser_mutex_);
    // The counts go on across modes, as the console's only grow.
    carried_ = Sum(carried_, parser_->counters());
    parser_.emplace(frame_bytes);
    reported_ = {};
    std::lock_guard<xe_mutex> lock(mutex_);
    latest_.clear();
  }

  void AddPacket(const uint8_t* packet, size_t length) {
    std::lock_guard<xe_mutex> parser_lock(parser_mutex_);
    const uint32_t bad_headers = parser_->counters().bad_headers;
    const uint32_t unknown_types = parser_->counters().unknown_types;
    bool completed = false;
    parser_->Feed(packet, length, [&](std::vector<uint8_t>& frame) {
      {
        std::lock_guard<xe_mutex> lock(mutex_);
        latest_.swap(frame);
        ++latest_sequence_;
      }
      completed = true;
    });
    // One count per packet: resyncing inside a bad packet tries every 'R'.
    if (parser_->counters().bad_headers != bad_headers ||
        parser_->counters().unknown_types != unknown_types) {
      ++bad_packets_;
    }
    if (completed) {
      if (*on_frame_) {
        (*on_frame_)();
      }
      ReportStats();
    }
  }

  // Every 300 frames (10 s at 30 fps), what the parser threw away on the way:
  // frames cut short by a new start, bytes past the frame, packets out of
  // sync, and the specials the camera sends.
  void ReportStats() {
    const auto& c = parser_->counters();
    if (c.frames % 300 != 0) {
      return;
    }
    const uint32_t restarts = c.restarts - reported_.restarts;
    const uint32_t overflows = c.overflows - reported_.overflows;
    const uint32_t out_of_sync = bad_packets_ - reported_bad_packets_;
    reported_bad_packets_ = bad_packets_;
    const uint32_t specials = c.specials - reported_.specials;
    reported_ = c;
    if (restarts || overflows || out_of_sync || specials) {
      // The first window always has a frame or two: the streams open in the
      // middle of one of the camera's packets.
      if (c.frames == 300) {
        XELOGI(
            "Kinect: {} stream: first 300 frames; {} cut short, {} too long, "
            "{} packets out of sync, {} specials (last {:04X})",
            name_, restarts, overflows, out_of_sync, specials,
            c.last_special);
      } else {
        XELOGW(
            "Kinect: {} stream: 300 frames; {} cut short, {} too long, {} "
            "packets out of sync, {} specials (last {:04X})",
            name_, restarts, overflows, out_of_sync, specials,
            c.last_special);
      }
    } else if (c.frames % 1800 == 0) {
      XELOGI("Kinect: {} stream: {} frames, none dropped", name_, c.frames);
    }
  }

  kernel::util::KinectStreamCounters counters() const {
    std::lock_guard<xe_mutex> parser_lock(parser_mutex_);
    return Sum(carried_, parser_->counters());
  }

  static kernel::util::KinectStreamCounters Sum(
      const kernel::util::KinectStreamCounters& a,
      const kernel::util::KinectStreamCounters& b) {
    kernel::util::KinectStreamCounters c = b;
    c.frames += a.frames;
    c.starts += a.starts;
    c.middles += a.middles;
    c.ends += a.ends;
    c.specials += a.specials;
    c.unknown_types += a.unknown_types;
    c.bad_headers += a.bad_headers;
    c.overflows += a.overflows;
    c.restarts += a.restarts;
    return c;
  }

  // A new session: called before any transfer of it is submitted.
  void Reset() {
    std::lock_guard<xe_mutex> parser_lock(parser_mutex_);
    parser_->Reset();
  }

  uint32_t Copy(uint32_t after, std::vector<uint8_t>& out) {
    std::lock_guard<xe_mutex> lock(mutex_);
    if (latest_sequence_ == after || latest_.empty()) {
      return 0;
    }
    out = latest_;
    return latest_sequence_;
  }

 private:
  const char* const name_;
  // Guards parser_ against Reconfigure, which runs off the event thread.
  mutable xe_mutex parser_mutex_;
  std::optional<kernel::util::KinectStreamParser> parser_;
  // What the parsers before the last Reconfigure counted.
  kernel::util::KinectStreamCounters carried_;
  const std::function<void()>* const on_frame_;
  kernel::util::KinectStreamCounters reported_;
  uint32_t bad_packets_ = 0;
  uint32_t reported_bad_packets_ = 0;
  xe_mutex mutex_;
  std::vector<uint8_t> latest_;
  uint32_t latest_sequence_ = 0;
};

class UsbCameraLibusb : public UsbCamera {
 public:
  ~UsbCameraLibusb() override {
    UnregisterOpenCamera(this);
    Close();
  }

  bool Initialize(bool use_usbdk, std::function<void()> on_frame) {
    on_frame_ = std::move(on_frame);
    use_usbdk_ = use_usbdk;
    if (libusb_init(&context_) < 0) {
      context_ = nullptr;
      return false;
    }
#if XE_PLATFORM_WIN32
    if (use_usbdk) {
      const int result = libusb_set_option(context_, LIBUSB_OPTION_USE_USBDK);
      if (result < 0) {
        XELOGW("Kinect: UsbDk is not available ({}), using WinUSB",
               libusb_error_name(result));
        use_usbdk = false;
      }
    }
    backend_ = use_usbdk ? "UsbDk" : "WinUSB";
#else
    // UsbDk is a Windows driver; libusb picks the one native backend here.
    static_cast<void>(use_usbdk);
    backend_ = "usbfs";
#endif
    handle_ = OpenDevice(context_, &product_id_);
    if (!handle_) {
      return false;
    }
    // Takes the camera interface from a kernel driver (gspca_kinect on Linux)
    // while it's claimed; a backend without kernel drivers reports
    // LIBUSB_ERROR_NOT_SUPPORTED, which is fine.
    libusb_set_auto_detach_kernel_driver(handle_, 1);
    const int claim_result = libusb_claim_interface(handle_, 0);
    if (claim_result < 0) {
      XELOGE("Kinect: cannot claim the camera interface ({})",
             libusb_error_name(claim_result));
      return false;
    }
    // 02BF streams from alternate setting 1 (17559, 0x801504CC).
    if (kernel::util::kinect_models::CameraUsesAltSetting1(product_id_)) {
      const int alt_result = libusb_set_interface_alt_setting(handle_, 0, 1);
      if (alt_result < 0) {
        XELOGE("Kinect: cannot select the camera's alternate setting 1 ({})",
               libusb_error_name(alt_result));
        return false;
      }
    }
    DrainReplies();
    // The console's sequencer (17559, 0x8015200C): version and sensor
    // description, then (through the xam) the field calibration, the fixed
    // parameters and the algorithm parameters, then the ready poll.
    if (!ReadFirmwareVersion()) {
      XELOGE("Kinect: the camera doesn't answer commands");
      return false;
    }
    ReadFieldCalibration();
    if (!ReadCalibration()) {
      XELOGE("Kinect: cannot read camera calibration");
      return false;
    }

    running_ = true;
    event_thread_ =
        xe::threading::Thread::Create({}, [this]() { EventLoop(); });
    if (!event_thread_) {
      XELOGE("Kinect: cannot create the USB event thread");
      return false;
    }
    event_thread_->set_name("Kinect USB Events");

    WaitUntilReady();

    // The registers go first and the isochronous streams after, as the
    // console does (9.5 item 3 of docs/kixenia/kinect/windows-runtime-1.8.md).
    // Starting the color sensor while the depth stream is already running
    // makes the camera send a burst of packets whose 'RB' header is shifted
    // or cut, which costs frames at startup.
    // The kernel 17559's lists (kinect_register_lists.h): the depth one
    // leaves depth mirroring (0x17) as the firmware has it.
    if (!WriteRegisters(kernel::util::kKinectDepthStartRegisters)) {
      XELOGE("Kinect: cannot start the depth stream");
      return false;
    }
    if (!WriteColorRegisters(color_mode_)) {
      XELOGE("Kinect: cannot start the color stream");
      return false;
    }
    color_mode_applied_ = true;
    if (!StartIso(kDepthEndpoint, depth_) ||
        !StartIso(kColorEndpoint, color_)) {
      XELOGE("Kinect: cannot start the isochronous streams");
      return false;
    }
    XELOGI("Kinect: camera streaming via {}", backend_);
    return true;
  }

  const UsbCameraCalibration& calibration() const override {
    return calibration_;
  }

  bool connected() const override { return !lost_; }

  bool Reconnect() override {
    Close();
    stopping_ = false;
    in_flight_ = 0;
    tag_ = 0;
    for (IsoStream* stream : {&depth_, &color_}) {
      stream->failed_transfers = 0;
      stream->packet_errors = {};
      stream->retired_transfers = 0;
    }
    depth_frames_.Reset();
    color_frames_.Reset();
    bool opened;
    {
      std::lock_guard<xe_mutex> lock(close_mutex_);
      opened = Initialize(use_usbdk_, std::function<void()>(on_frame_));
    }
    if (!opened) {
      Close();
      return false;
    }
    lost_ = false;
    return true;
  }

  void Stop() override { Close(); }

  bool ReadParameter(uint16_t id, uint16_t& value) override {
    // Commands share the control endpoint and the tag with Close; the
    // streams keep running meanwhile.
    std::lock_guard<xe_mutex> lock(close_mutex_);
    if (!handle_ || !running_) {
      return false;
    }
    const uint16_t payload[1] = {id};
    uint8_t reply[kMaxReplyBytes];
    const int length = SendCommand(kCommandReadRegister, payload,
                                   sizeof(payload), reply, sizeof(reply));
    // {status, value}, both 16-bit.
    if (length < 4 || reply[0] || reply[1]) {
      return false;
    }
    value = static_cast<uint16_t>(reply[2] | (reply[3] << 8));
    return true;
  }

  uint32_t CopyDepthFrame(uint32_t after,
                          std::vector<uint8_t>& packed_depth) override {
    return depth_frames_.Copy(after, packed_depth);
  }

  uint32_t CopyColorFrame(uint32_t after,
                          std::vector<uint8_t>& bayer) override {
    return color_frames_.Copy(after, bayer);
  }

  // The kernel writes the mode's list (0x801502D8): Bayer for 1, YUV for 3,
  // nothing for any other mode, which keeps color stopped here.
  bool WriteColorRegisters(uint32_t mode) {
    switch (mode) {
      case kernel::util::kKinectColorModeBayer:
        return WriteRegisters(kernel::util::kKinectColorStartRegisters);
      case kernel::util::kKinectColorModeYuv:
        return WriteRegisters(kernel::util::kKinectColorYuvStartRegisters);
      default:
        return WriteRegisters({{0x05, 0x00}});
    }
  }

  bool SetColorMode(uint32_t mode) override {
    std::lock_guard<xe_mutex> lock(close_mutex_);
    if (mode == color_mode_ && color_mode_applied_) {
      return true;
    }
    if (mode != color_mode_) {
      color_frames_.Reconfigure(std::max<size_t>(
          kernel::util::KinectColorFrameBytes(mode), 1));
      color_mode_ = mode;
    }
    // A camera that is away gets the mode when Initialize opens it again.
    color_mode_applied_ = false;
    if (!handle_ || !running_ || lost_) {
      return true;
    }
    // Color stops first, as both lists start with 05<-0, so no frame of the
    // old size gets into the new assembler.
    if (!WriteRegisters({{0x05, 0x00}}) || !WriteColorRegisters(mode)) {
      XELOGW("Kinect: color mode {} not set", mode);
      return false;
    }
    color_mode_applied_ = true;
    XELOGI("Kinect: color mode {}", mode);
    return true;
  }

  uint32_t color_mode() const override { return color_mode_; }

  UsbCameraPacketStats packet_stats() const override {
    const auto depth = depth_frames_.counters();
    const auto color = color_frames_.counters();
    UsbCameraPacketStats stats;
    stats.depth_starts = depth.starts;
    stats.depth_middles = depth.middles;
    stats.depth_ends = depth.ends;
    stats.color_starts = color.starts;
    stats.color_middles = color.middles;
    stats.color_ends = color.ends;
    stats.out_of_sync = depth.unknown_types + color.unknown_types;
    stats.overflows = depth.overflows + color.overflows;
    stats.restarts = depth.restarts + color.restarts;
    return stats;
  }

 private:
  struct IsoStream {
    std::vector<libusb_transfer*> transfers;
    std::vector<std::unique_ptr<uint8_t[]>> buffers;
    uint32_t failed_transfers = 0;
    kernel::util::KinectIsoPacketErrors packet_errors;
    uint32_t retired_transfers = 0;
  };

  void Close() {
    std::lock_guard<xe_mutex> lock(close_mutex_);
    if (handle_ && running_ && !lost_) {
      WriteRegisters({{0x06, 0x00}, {0x05, 0x00}});
    }
    stopping_ = true;
    for (IsoStream* stream : {&depth_, &color_}) {
      for (libusb_transfer* transfer : stream->transfers) {
        libusb_cancel_transfer(transfer);
      }
    }
    // Keep handling events until every transfer has come back.
    const auto deadline = std::chrono::steady_clock::now() + kCloseTimeout;
    while (in_flight_ > 0 && std::chrono::steady_clock::now() < deadline) {
      xe::threading::Sleep(kCloseWaitInterval);
    }
    running_ = false;
    if (event_thread_) {
      xe::threading::Wait(event_thread_.get(), false);
      event_thread_.reset();
    }
    if (in_flight_ > 0) {
      // Freeing a transfer that libusb still owns is unsafe, so leak them.
      XELOGW("Kinect: leaking {} USB transfers still in flight",
             in_flight_.load());
      for (IsoStream* stream : {&depth_, &color_}) {
        for (auto& buffer : stream->buffers) {
          static_cast<void>(buffer.release());
        }
      }
    } else {
      for (IsoStream* stream : {&depth_, &color_}) {
        for (libusb_transfer* transfer : stream->transfers) {
          libusb_free_transfer(transfer);
        }
      }
    }
    for (IsoStream* stream : {&depth_, &color_}) {
      stream->transfers.clear();
      stream->buffers.clear();
    }
    if (handle_) {
      // Back to the setting without bandwidth (0x801506DC).
      if (kernel::util::kinect_models::CameraUsesAltSetting1(product_id_) &&
          !lost_) {
        libusb_set_interface_alt_setting(handle_, 0, 0);
      }
      libusb_release_interface(handle_, 0);
      libusb_close(handle_);
      handle_ = nullptr;
    }
    if (context_) {
      libusb_exit(context_);
      context_ = nullptr;
    }
  }

  void EventLoop() {
    timeval timeout = {0, kEventTimeoutUs};
    bool error_logged = false;
    while (running_) {
      const int result = libusb_handle_events_timeout(context_, &timeout);
      if (result < 0 && result != LIBUSB_ERROR_INTERRUPTED) {
        // After the device goes away or the context is bad this returns at
        // once, which would spin the thread until running_ clears.
        if (!error_logged) {
          XELOGW("Kinect: libusb_handle_events failed: {}",
                 libusb_error_name(result));
          error_logged = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
    }
  }

  // Throws away replies left over from an earlier session.
  void DrainReplies() {
    uint8_t reply[kMaxReplyBytes];
    for (int i = 0; i < kMaxDrainedReplies; ++i) {
      if (libusb_control_transfer(handle_, kVendorRequestIn, 0, 0, 0, reply,
                                  sizeof(reply), kDrainTimeoutMs) <= 0) {
        break;
      }
    }
  }

  // Returns the reply payload size, or -1.
  int SendCommand(uint16_t command, const void* payload, size_t payload_bytes,
                  uint8_t* reply, size_t reply_capacity) {
    uint8_t out[kMaxCommandBytes] = {};
    auto header = reinterpret_cast<CommandHeader*>(out);
    std::memcpy(header->magic, kHostMagic, sizeof(kHostMagic));
    header->length = static_cast<uint16_t>(payload_bytes / 2);
    header->command = command;
    header->tag = tag_;
    if (payload_bytes) {
      std::memcpy(out + sizeof(CommandHeader), payload, payload_bytes);
    }
    if (libusb_control_transfer(
            handle_, kVendorRequestOut, 0, 0, 0, out,
            static_cast<uint16_t>(sizeof(CommandHeader) + payload_bytes),
            kControlTimeoutMs) < 0) {
      return -1;
    }

    const uint16_t tag = tag_++;
    uint8_t in[kMaxReplyBytes];
    const auto deadline = std::chrono::steady_clock::now() + kReplyTimeout;
    while (std::chrono::steady_clock::now() < deadline) {
      const int length =
          libusb_control_transfer(handle_, kVendorRequestIn, 0, 0, 0, in,
                                  sizeof(in), kControlTimeoutMs);
      auto reply_header = reinterpret_cast<const CommandHeader*>(in);
      if (length >= static_cast<int>(sizeof(CommandHeader)) &&
          length != sizeof(in) &&
          std::memcmp(reply_header->magic, kCameraMagic,
                      sizeof(kCameraMagic)) == 0 &&
          reply_header->tag == tag && reply_header->command == command) {
        const size_t reply_bytes = length - sizeof(CommandHeader);
        std::memcpy(reply, in + sizeof(CommandHeader),
                    std::min(reply_bytes, reply_capacity));
        return static_cast<int>(reply_bytes);
      }
      xe::threading::Sleep(kReplyPollInterval);
    }
    return -1;
  }

  template <size_t N>
  bool WriteRegisters(
      const std::array<kernel::util::KinectRegisterWrite, N>& writes) {
    for (const auto& w : writes) {
      if (!WriteRegisters({{w.reg, w.value}})) {
        return false;
      }
    }
    return true;
  }

  bool WriteRegisters(
      std::initializer_list<std::pair<uint16_t, uint16_t>> writes) {
    for (const auto& [reg, value] : writes) {
      const uint16_t payload[2] = {reg, value};
      uint8_t reply[16];
      if (SendCommand(kCommandWriteRegister, payload, sizeof(payload), reply,
                      sizeof(reply)) < 0) {
        XELOGE("Kinect: register {:04X} write failed", reg);
        return false;
      }
    }
    return true;
  }

  // Sends a command of the sequencer as the console does: again while the
  // reply fails or is shorter than |min_length|, up to four sends
  // (0x80151F94). Returns the last reply's length, or -1.
  int SendStep(uint16_t command, const void* payload, size_t payload_bytes,
               uint8_t* reply, size_t reply_capacity, size_t min_length) {
    int length = -1;
    for (int attempt = 0; attempt < kinect_startup::kStepAttempts; ++attempt) {
      length = SendCommand(command, payload, payload_bytes, reply,
                           reply_capacity);
      if (length >= static_cast<int>(min_length)) {
        return length;
      }
    }
    return length;
  }

  // Steps 0 and 1: GM 0x00 (version) and GM 0x80 (sensor description),
  // both without payload. The console stops the sensor when they fail; here
  // the camera is still used, without the version. False only when the
  // first GM 0x00 gets no reply at all: a camera that doesn't answer isn't
  // asked again and again while Reconnect holds close_mutex_.
  bool ReadFirmwareVersion() {
    uint8_t reply[kMaxReplyBytes];
    int length = SendCommand(kinect_startup::kCommandVersion, nullptr, 0,
                             reply, sizeof(reply));
    if (length < 0) {
      return false;
    }
    if (length < static_cast<int>(kinect_startup::kVersionReplyMin)) {
      length = SendStep(kinect_startup::kCommandVersion, nullptr, 0, reply,
                        sizeof(reply), kinect_startup::kVersionReplyMin);
    }
    if (length >= static_cast<int>(kinect_startup::kVersionReplyMin)) {
      const size_t data = std::min<size_t>(
          length - kinect_startup::kReplyStatusBytes,
          calibration_.firmware_version.size());
      std::memcpy(calibration_.firmware_version.data(),
                  reply + kinect_startup::kReplyStatusBytes, data);
      calibration_.has_firmware_version = true;
      // Major, minor, build as PsCam code 13 orders them (+4, +5, +6).
      XELOGI("Kinect: camera firmware {}.{} build {}",
             calibration_.firmware_version[1],
             calibration_.firmware_version[0],
             kinect_startup::LoadLe16(calibration_.firmware_version.data() +
                                      2));
    } else {
      XELOGW("Kinect: camera version (GM 0x00) not read ({})", length);
    }
    length = SendStep(kinect_startup::kCommandSensorInfo, nullptr, 0, reply,
                      sizeof(reply), kinect_startup::kSensorInfoReplyMin);
    calibration_.color_implementation = kinect_startup::ColorImplementation(
        reply, length < 0 ? 0 : size_t(length));
    if (!calibration_.color_implementation) {
      XELOGW("Kinect: camera description (GM 0x80) not read ({})", length);
    }
    return true;
  }

  // Steps 7 to 9: GM 0x8D until the sensor says it is ready, 800 ms apart.
  // The console asks for as long as it takes; here it gives up after
  // kReadyTimeout and streams anyway.
  void WaitUntilReady() {
    const auto deadline = std::chrono::steady_clock::now() + kReadyTimeout;
    uint8_t reply[kMaxReplyBytes];
    int rounds = 0;
    while (true) {
      const int length =
          SendStep(kinect_startup::kCommandStatus, nullptr, 0, reply,
                   sizeof(reply), kinect_startup::kStatusReplyMin);
      const auto status = kinect_startup::ParseStatusReply(
          reply, length < 0 ? 0 : size_t(length));
      if (status == kinect_startup::StatusReply::kReady) {
        if (rounds) {
          XELOGI("Kinect: camera ready after {} status polls", rounds + 1);
        }
        return;
      }
      if (status == kinect_startup::StatusReply::kFailed) {
        XELOGW("Kinect: camera status (GM 0x8D) not read ({})", length);
        return;
      }
      if (std::chrono::steady_clock::now() >= deadline) {
        XELOGW("Kinect: camera not ready after {} status polls; streaming "
               "anyway",
               rounds + 1);
        return;
      }
      ++rounds;
      xe::threading::Sleep(
          std::chrono::milliseconds(kinect_startup::kStatusPollMs));
    }
  }

  // Steps 3 to 6: GM 0x04 with one word {0} (0x80152088), then the
  // algorithm parameters 0x00, 0xC0 and 0x40, in the console's order.
  bool ReadCalibration() {
    uint8_t reply[kMaxReplyBytes];
    const uint16_t fixed_payload[1] = {};
    int length = SendStep(kCommandReadFixedParameters, fixed_payload,
                          sizeof(fixed_payload), reply, sizeof(reply),
                          kZeroPlaneOffset + 4 * sizeof(float));
    if (length < static_cast<int>(kZeroPlaneOffset + 4 * sizeof(float))) {
      return false;
    }
    const uint8_t* zero_plane = reply + kZeroPlaneOffset;
    std::memcpy(&calibration_.dcmos_emitter_distance, zero_plane, 4);
    std::memcpy(&calibration_.dcmos_rcmos_distance, zero_plane + 4, 4);
    std::memcpy(&calibration_.reference_distance, zero_plane + 8, 4);
    std::memcpy(&calibration_.reference_pixel_size, zero_plane + 12, 4);

    // Algorithm parameters for 640x480 at 30 fps, after a 2-byte prefix.
    const uint16_t shift_payload[5] = {0x00, 0, 1, 30, 0};
    length = SendStep(kCommandReadAlgorithmParameters, shift_payload,
                      sizeof(shift_payload), reply, sizeof(reply), 4);
    if (length < 4) {
      return false;
    }
    std::memcpy(&calibration_.const_shift, reply + 2, 2);

    // After the prefix, 4 bytes the console doesn't use, then the scale and
    // the offset as little-endian floats. Optional: without them the table is
    // built as the kernel does for values it doesn't trust.
    const uint16_t correction_payload[5] = {0xC0, 0, 1, 30, 0};
    length = SendStep(kCommandReadAlgorithmParameters, correction_payload,
                      sizeof(correction_payload), reply, sizeof(reply),
                      2 + 12);
    if (length >= 2 + 12) {
      std::memcpy(&calibration_.depth_scale, reply + 6, 4);
      std::memcpy(&calibration_.depth_offset, reply + 10, 4);
    } else {
      XELOGW("Kinect: depth correction not read ({}), using 1 and 0", length);
    }

    const uint16_t registration_payload[5] = {0x40, 0, 1, 30, 0};
    length = SendStep(kCommandReadAlgorithmParameters, registration_payload,
                      sizeof(registration_payload), reply, sizeof(reply),
                      2 + calibration_.registration.size());
    if (length != 2 + static_cast<int>(calibration_.registration.size())) {
      return false;
    }
    std::memcpy(calibration_.registration.data(), reply + 2,
                calibration_.registration.size());
    return true;
  }

  // Reads only: the console also writes this file when a title stores a
  // calibration, which isn't done to the sensor here.
  void ReadFieldCalibration() {
    uint8_t reply[kMaxReplyBytes];
    // The list, as the xam asks for it, from index 0 on while replies come.
    bool found = false;
    uint16_t file_id = 0;
    uint32_t file_size = 0;
    uint16_t next = 0;
    for (int request = 0; request < 8 && !found; ++request) {
      const uint16_t list_payload[1] = {next};
      const int length = SendCommand(kCommandFileList, list_payload,
                                     sizeof(list_payload), reply, sizeof(reply));
      // After the 2-byte status, entries of id, type, version, flash offset,
      // size, crc, attributes and a reserved word, little-endian.
      const int entries = length >= 2 ? (length - 2) / int(kFileEntryBytes) : 0;
      if (entries <= 0) {
        break;
      }
      for (int i = 0; i < entries; ++i) {
        const uint8_t* entry = reply + 2 + i * kFileEntryBytes;
        uint32_t offset;
        std::memcpy(&offset, entry + 8, 4);
        if (offset == kFieldCalibrationFlashOffset) {
          std::memcpy(&file_id, entry, 2);
          std::memcpy(&file_size, entry + 12, 4);
          found = true;
          break;
        }
      }
      next = uint16_t(next + entries);
    }
    if (!found) {
      XELOGI("Kinect: no depth field calibration in the sensor's flash");
      return;
    }
    std::array<uint8_t, kFieldCalibrationFileBytes> file = {};
    size_t done = 0;
    while (done < file.size()) {
      // File id, then the offset in 16-bit words.
      uint8_t download_payload[6];
      std::memcpy(download_payload, &file_id, 2);
      const uint32_t word_offset = uint32_t(done / 2);
      std::memcpy(download_payload + 2, &word_offset, 4);
      const int length =
          SendCommand(kCommandDownloadFile, download_payload,
                      sizeof(download_payload), reply, sizeof(reply));
      if (length <= 2) {
        break;
      }
      const size_t bytes = std::min(size_t(length - 2), file.size() - done);
      std::memcpy(file.data() + done, reply + 2, bytes);
      done += bytes;
    }
    if (done < file.size()) {
      XELOGW("Kinect: depth field calibration file (id {}, {} bytes) not read",
             file_id, file_size);
      return;
    }
    std::memcpy(calibration_.field_calibration.data(),
                file.data() + kFieldCalibrationDataOffset,
                calibration_.field_calibration.size());
    calibration_.has_field_calibration = true;
  }

  static void LIBUSB_CALL OnTransfer(libusb_transfer* transfer) {
    auto self = static_cast<UsbCameraLibusb*>(transfer->user_data);
    const bool is_depth = transfer->endpoint == kDepthEndpoint;
    FrameAssembler* frames =
        is_depth ? &self->depth_frames_ : &self->color_frames_;
    IsoStream& stream = is_depth ? self->depth_ : self->color_;
    if (transfer->status != LIBUSB_TRANSFER_COMPLETED && !self->stopping_ &&
        stream.failed_transfers++ < kMaxTransferWarnings) {
      XELOGW("Kinect: {} transfer status {}", is_depth ? "depth" : "color",
             static_cast<int>(transfer->status));
    }
    // Each packet on its own, as the console's completion does (0x801523EC):
    // a bad packet is skipped, not the whole transfer, and short packets are
    // parsed. Only a completed transfer has its packet descriptors filled in
    // on every backend (on Windows an error leaves the previous ones).
    if (transfer->status == LIBUSB_TRANSFER_COMPLETED && !self->stopping_) {
      const uint8_t* buffer = transfer->buffer;
      for (int i = 0; i < transfer->num_iso_packets; ++i) {
        const libusb_iso_packet_descriptor& packet =
            transfer->iso_packet_desc[i];
        switch (stream.packet_errors.OnPacket(
            packet.status == LIBUSB_TRANSFER_COMPLETED,
            packet.status == LIBUSB_TRANSFER_CANCELLED)) {
          case kernel::util::KinectIsoPacketAction::kParse:
            if (packet.actual_length) {
              frames->AddPacket(buffer, packet.actual_length);
            }
            break;
          case kernel::util::KinectIsoPacketAction::kSkip:
            break;
          case kernel::util::KinectIsoPacketAction::kRetireTransfer:
            // 17 bad packets in a row: the console does not queue this
            // transfer again.
            --self->in_flight_;
            ++stream.retired_transfers;
            XELOGW(
                "Kinect: {} stream: 17 bad packets in a row (last status {}), "
                "transfer retired ({} of {} retired)",
                is_depth ? "depth" : "color", static_cast<int>(packet.status),
                stream.retired_transfers, stream.transfers.size());
            return;
        }
        buffer += packet.length;
      }
    }
    if (transfer->status == LIBUSB_TRANSFER_NO_DEVICE) {
      self->MarkLost();
    }
    if (self->stopping_ || transfer->status == LIBUSB_TRANSFER_NO_DEVICE) {
      --self->in_flight_;
      return;
    }
    const int result = libusb_submit_transfer(transfer);
    if (result < 0) {
      if (result == LIBUSB_ERROR_NO_DEVICE) {
        self->MarkLost();
      }
      --self->in_flight_;
      if (stream.failed_transfers++ < kMaxTransferWarnings) {
        XELOGW("Kinect: cannot resubmit a {} transfer ({})",
               is_depth ? "depth" : "color", libusb_error_name(result));
      }
    }
  }

  void MarkLost() {
    if (!lost_.exchange(true)) {
      XELOGW("Kinect: the camera went away from the USB bus");
    }
  }

  bool StartIso(unsigned char endpoint, IsoStream& stream) {
    // On 02BF the streams' packets are those of alternate setting 1.
    const int packet_size =
        kernel::util::kinect_models::CameraUsesAltSetting1(product_id_)
            ? libusb_get_max_alt_packet_size(libusb_get_device(handle_), 0, 1,
                                             endpoint)
            : libusb_get_max_iso_packet_size(libusb_get_device(handle_),
                                             endpoint);
    if (packet_size <= 0) {
      return false;
    }
    for (int i = 0; i < kTransfersPerStream; ++i) {
      libusb_transfer* transfer = libusb_alloc_transfer(kPacketsPerTransfer);
      auto buffer =
          std::make_unique<uint8_t[]>(packet_size * kPacketsPerTransfer);
      libusb_fill_iso_transfer(transfer, handle_, endpoint, buffer.get(),
                               packet_size * kPacketsPerTransfer,
                               kPacketsPerTransfer, OnTransfer, this, 0);
      libusb_set_iso_packet_lengths(transfer, packet_size);
      stream.transfers.push_back(transfer);
      stream.buffers.push_back(std::move(buffer));
      ++in_flight_;
        if (libusb_submit_transfer(transfer) < 0) {
        --in_flight_;
        return false;
      }
    }
    return true;
  }

  libusb_context* context_ = nullptr;
  libusb_device_handle* handle_ = nullptr;
  // 02AE, or 02BF.
  uint16_t product_id_ = kernel::util::kinect_models::kCameraPid;
  const char* backend_ = "libusb";
  uint16_t tag_ = 0;
  UsbCameraCalibration calibration_;
  std::function<void()> on_frame_;
  FrameAssembler depth_frames_{"depth", kDepthFrameBytes, &on_frame_};
  FrameAssembler color_frames_{"color", kColorFrameBytes, &on_frame_};
  // The console's color mode (ctx+516); Bayer until a title sets another.
  uint32_t color_mode_ = kernel::util::kKinectColorModeBayer;
  // Whether the sensor got color_mode_'s registers.
  bool color_mode_applied_ = true;
  IsoStream depth_;
  IsoStream color_;
  std::atomic<bool> running_ = false;
  std::atomic<bool> stopping_ = false;
  std::atomic<bool> lost_ = false;
  std::atomic<int> in_flight_ = 0;
  bool use_usbdk_ = true;
  std::unique_ptr<xe::threading::Thread> event_thread_;
  xe_mutex close_mutex_;

  friend void CloseOpenCameras();
};

// The emulator exits via std::quick_exit, which skips destructors; without
// this UsbDk (Windows) keeps the camera detached from its driver and usbfs
// (Linux) leaves the kernel driver detached until the sensor is replugged.
xe_mutex g_open_cameras_mutex;
std::vector<UsbCameraLibusb*> g_open_cameras;

void CloseOpenCameras() {
  std::lock_guard<xe_mutex> lock(g_open_cameras_mutex);
  for (UsbCameraLibusb* camera : g_open_cameras) {
    camera->Close();
  }
}

void RegisterOpenCamera(UsbCameraLibusb* camera) {
  static std::once_flag handler_registered;
  std::call_once(handler_registered,
                 []() { std::at_quick_exit(CloseOpenCameras); });
  std::lock_guard<xe_mutex> lock(g_open_cameras_mutex);
  g_open_cameras.push_back(camera);
}

void UnregisterOpenCamera(UsbCameraLibusb* camera) {
  std::lock_guard<xe_mutex> lock(g_open_cameras_mutex);
  g_open_cameras.erase(
      std::remove(g_open_cameras.begin(), g_open_cameras.end(), camera),
      g_open_cameras.end());
}

}  // namespace

std::unique_ptr<UsbCamera> UsbCamera::Open(bool use_usbdk,
                                           std::function<void()> on_frame) {
  auto camera = std::make_unique<UsbCameraLibusb>();
  if (!camera->Initialize(use_usbdk, std::move(on_frame))) {
    return nullptr;
  }
  RegisterOpenCamera(camera.get());
  return camera;
}

std::string ReadSerialNumber() {
  libusb_context* context;
  if (libusb_init(&context) < 0) {
    return {};
  }
  std::string serial_number;
  if (libusb_device_handle* handle = OpenDevice(context)) {
    libusb_device_descriptor descriptor;
    unsigned char serial[64];
    if (libusb_get_device_descriptor(libusb_get_device(handle), &descriptor) ==
            0 &&
        descriptor.iSerialNumber) {
      const int length = libusb_get_string_descriptor_ascii(
          handle, descriptor.iSerialNumber, serial, sizeof(serial));
      if (length > 0) {
        serial_number.assign(reinterpret_cast<char*>(serial), length);
      }
    }
    libusb_close(handle);
  }
  libusb_exit(context);
  return serial_number;
}

}  // namespace kinect
}  // namespace hid
}  // namespace xe
