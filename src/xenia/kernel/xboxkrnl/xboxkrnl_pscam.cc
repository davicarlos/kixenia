/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

// PsCamDeviceRequest (0x30D), the console's driver of the Kinect cameras.
// Titles' NUI runtimes talk to it directly: a request starts with a code, has
// its completion routine at +0x14, called with (request, status, bytes), and
// the reply in the request. Frame reads (code 5) complete when a frame comes;
// the others at once, through the same completion.
//
// The order 4D53090F and 4D5308C9 send them in, once the state (code 0) is
// ready: 27 start, 35 color settings, 24 depth table, 33, 13 version, 14
// registration, 25 frame timing, then reads, and 36 now and then.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

#include "xenia/base/clock.h"
#include "xenia/base/cvar.h"
#include "xenia/base/logging.h"
#include "xenia/base/string.h"
#include "xenia/base/threading.h"
#include "xenia/cpu/processor.h"
#include "xenia/hid/kinect/usb_camera.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/kinect/kinect_device.h"
#include "xenia/kernel/nui.h"
#include "xenia/kernel/util/depth_table.h"
#include "xenia/kernel/util/kinect_depth_output.h"
#include "xenia/kernel/util/kinect_register_lists.h"
#include "xenia/kernel/util/kinect_stats.h"
#include "xenia/kernel/util/kinect_version.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_private.h"
#include "xenia/kernel/xthread.h"
#include "xenia/xbox.h"

DEFINE_path(kinect_record_path, "",
            "Record every frame the Kinect gives titles into this directory, "
            "in the format kinect_replay_path plays back.",
            "HID");

namespace xe {
namespace kernel {
namespace xboxkrnl {

namespace {

enum class PsCamCode : uint32_t {
  kGetState = 0,
  // Starts with color mode 1 (0x801505D0).
  kStartBayer = 1,
  kStop = 2,
  kReadFrame = 5,
  // The counters, at fixed offsets (0x8014CF04).
  kStats = 8,
  kVersion = 13,
  kRegistration = 14,
  kTimeSync = 15,
  // The color mode to +4 and the depth mode to +8.
  kGetModes = 18,
  kDepthTable = 24,
  kTiming = 25,
  // The status of the last sensor event to +4 (0x8014CE50).
  kStatus = 29,
  // The counters' three blocks, as long as the title asks (0x8014CFA8).
  kStatBlocks = 37,
  // Starts with the color mode at +0x1C: 1 Bayer, 3 YUV, other no color
  // (0x801505C0).
  kStart = 27,
  // Unpacks a packed depth frame the title holds (0x80151748).
  kUnpackDepth = 30,
  // +0x1C: nonzero leaves depth frames packed for the title to unpack
  // (ctx+7664, read at 0x8014F180). Titles send 1.
  kDepthPacked = 33,
  kSetColorSettings = 35,
  kGetColorSettings = 36,
  // The depth field calibration to run with: 48 bytes from +0x04
  // (0x8014CDF4).
  kApplyDepthCalibration = 40,
  // The sensor's depth correction: scale at +0x04, offset at +0x08
  // (0x8014CE34).
  kSensorDepthCorrection = 41,
  // The depth field calibration code 40 applied: 48 bytes to +0x04
  // (0x8014CE18; XamNuiGetLoadedDepthCalibration, 0x817FCB40, takes two).
  kLoadedDepthCalibration = 44,
};

// Code 0's reply.
enum PsCamState : uint32_t {
  kStateAbsent = 0,
  kStateStreaming = 2,
  kStateReady = 4,
};

// Code 5's streams.
enum PsCamStream : uint32_t {
  kStreamColor = 2,
  kStreamDepth = 4,
};

// Titles test for version 5 with a nonzero minor before using the
// registration reply (4D53090F at 0x82F4BE38): a Kinect 1473 reports 5.1.

constexpr uint32_t kNoCompletionRoutine = 0xFFFFFFFF;
// How long a stop waits for the worker to leave a title's completion routine.
constexpr auto kStopTimeout = std::chrono::milliseconds(2000);
constexpr uint32_t kFrameWidth = 640;
constexpr uint32_t kFrameHeight = 480;
constexpr uint32_t kFramePeriodMicroseconds = 33333;
constexpr uint32_t kColorFrameBytes = kFrameWidth * kFrameHeight;

// libfreenect's registration constants (src/registration.c).
constexpr uint16_t kShiftToDepthPixelConst = 10;
constexpr double kShiftToDepthConstOffset = 0.375;

struct X_PSCAM_REQUEST {
  xe::be<uint32_t> code;
  xe::be<uint32_t> unknown_04[3];
  xe::be<uint32_t> context;
  xe::be<uint32_t> completion_routine;
};
static_assert_size(X_PSCAM_REQUEST, 0x18);

struct X_PSCAM_STATE_REQUEST {
  xe::be<uint32_t> code;
  xe::be<uint32_t> state;
};
static_assert_size(X_PSCAM_STATE_REQUEST, 0x8);

struct X_PSCAM_READ_REQUEST {
  X_PSCAM_REQUEST header;
  xe::be<uint32_t> stream;
  xe::be<uint32_t> buffer_ptr;
  xe::be<uint32_t> buffer_size;
  xe::be<uint32_t> unknown_24;
  // Gets an X_PSCAM_FRAME_INFO.
  xe::be<uint32_t> frame_info_ptr;
  // Color frames: the generation of the settings they were taken with.
  uint8_t settings_generation;
  uint8_t unknown_2D[3];
};
static_assert_size(X_PSCAM_READ_REQUEST, 0x30);

// What a read tells about its frame. The title's runtime stamps its image and
// skeleton frames with the time (4D53090F at 0x82F4B0C0), and 4D53090F feeds
// its Kinect menu only skeleton frames with a time other than 0 and -1 that
// changed (0x8294AA5C), taking it for milliseconds.
struct X_PSCAM_FRAME_INFO {
  xe::be<uint32_t> sequence;
  xe::be<uint32_t> unknown_04;
  xe::be<uint64_t> time_ms;
};
static_assert_size(X_PSCAM_FRAME_INFO, 0x10);

// The color camera settings the title's NUI runtime keeps, in two sets: while
// playing, and while Kinect ID captures faces. 16.16 fixed point.
constexpr uint32_t kSettingsPlay = 0x40000000;
constexpr uint32_t kSettingsIdentity = 0x80000000;
// Which values the title set itself.
constexpr uint32_t kSettingsHasExposureTime = 0x1;
constexpr uint32_t kSettingsHasGains = 0xE;
constexpr int32_t kFixedOne = 0x10000;

struct X_PSCAM_COLOR_SETTINGS {
  xe::be<uint32_t> flags;
  // 1 normal, 2 high quality color (NUI initialization flag 0x40).
  xe::be<uint32_t> color_mode;
  // Region the exposure is taken from: on, center in pixels from the image's.
  xe::be<uint32_t> region_enabled;
  xe::be<int32_t> region_x;
  xe::be<int32_t> region_y;
  // Stops, -1.75 to 1.75.
  xe::be<int32_t> exposure_compensation;
  // 1 the sensor's automatic exposure, 0 manual, 2 the title's own.
  xe::be<uint32_t> auto_exposure;
  // 0 to 3 frame periods automatic exposure may take.
  xe::be<uint32_t> auto_exposure_frames;
  // Metering window: left, top, width, height as fractions of the image.
  xe::be<int32_t> metering_window[4];
  // Red, green and blue gains, 2^x with x from -6 to 6.
  xe::be<int32_t> gains[3];
  // Manual exposure in milliseconds, 0 to 2000.
  xe::be<int32_t> exposure_time;
  // What the camera measured (read only); 4D53090F reads it after two
  // seconds of automatic exposure, taking 60 for 0.
  xe::be<uint32_t> measured;
  // The display's refresh rate.
  xe::be<int32_t> refresh_rate;
  // 0 while playing, 101 (kept as 6) while capturing faces; not understood.
  xe::be<uint32_t> mode;
  uint8_t unknown_4C[0x10];
};
static_assert_size(X_PSCAM_COLOR_SETTINGS, 0x5C);

struct X_PSCAM_COLOR_SETTINGS_REQUEST {
  X_PSCAM_REQUEST header;
  // Filled in by the driver; color frames carry it once the settings apply.
  xe::be<uint32_t> settings_generation;
  X_PSCAM_COLOR_SETTINGS settings;
};
static_assert_size(X_PSCAM_COLOR_SETTINGS_REQUEST, 0x78);

// Code 13 (17559, 0x8014CC78) writes 18 bytes from +4: the firmware
// version GM 0x00 read (util::kinect_version::PsCamVersionReply).
struct X_PSCAM_VERSION_REQUEST {
  xe::be<uint32_t> code;
  uint8_t major;
  uint8_t minor;
  uint8_t version[16];
  uint8_t unknown_16[2];
};
static_assert_size(X_PSCAM_VERSION_REQUEST, 0x18);

// Color-depth registration. 4D53090F (0x82F4B840) reads the 29 words and the
// shift parameters at the end; the block between isn't read by any title.
struct X_PSCAM_REGISTRATION_REQUEST {
  xe::be<uint32_t> code;
  xe::be<uint32_t> unknown_04;
  xe::be<uint32_t> registration[29];
  uint8_t unknown_7C[0x100C];
  // As libfreenect's freenect_init_depth_to_rgb uses them.
  xe::be<double> reference_distance;
  xe::be<double> reference_pixel_size;
  xe::be<uint16_t> frame_width;
  xe::be<uint16_t> shift_to_depth_pixel_const;
  uint8_t unknown_109C[4];
  xe::be<double> shift_to_depth_const_offset;
  xe::be<double> dcmos_rcmos_distance;
};
static_assert_size(X_PSCAM_REGISTRATION_REQUEST, 0x10B0);

// The table from raw depth to millimeters; without it titles take raw = mm.
struct X_PSCAM_DEPTH_TABLE_REQUEST {
  xe::be<uint32_t> code;
  // 1: depth frames the kernel unpacks keep the raw samples; anything else
  // maps them through the kernel's table (ctx+800).
  xe::be<uint32_t> table_mode;
  xe::be<uint32_t> table_ptr;
  xe::be<uint32_t> entry_count;
};
static_assert_size(X_PSCAM_DEPTH_TABLE_REQUEST, 0x10);

struct X_PSCAM_DEPTH_PACKED_REQUEST {
  xe::be<uint32_t> code;
  xe::be<uint32_t> unknown_04[6];
  xe::be<uint32_t> packed;
};
static_assert_size(X_PSCAM_DEPTH_PACKED_REQUEST, 0x20);

struct X_PSCAM_UNPACK_DEPTH_REQUEST {
  xe::be<uint32_t> code;
  xe::be<uint32_t> source_ptr;
  xe::be<uint32_t> source_length;
  xe::be<uint32_t> destination_ptr;
  // In: the destination's room; out: the bytes written.
  xe::be<uint32_t> length_ptr;
};
static_assert_size(X_PSCAM_UNPACK_DEPTH_REQUEST, 0x14);

struct X_PSCAM_START_REQUEST {
  xe::be<uint32_t> code;
  xe::be<uint32_t> unknown_04[6];
  xe::be<uint32_t> color_mode;
};
static_assert_size(X_PSCAM_START_REQUEST, 0x20);

struct X_PSCAM_MODES_REQUEST {
  xe::be<uint32_t> code;
  xe::be<uint32_t> color_mode;
  xe::be<uint32_t> depth_mode;
};
static_assert_size(X_PSCAM_MODES_REQUEST, 0xC);

struct X_PSCAM_TIMING_REQUEST {
  xe::be<uint32_t> code;
  xe::be<uint32_t> depth_frame_period;
  xe::be<uint32_t> unknown_08[4];
  xe::be<uint32_t> color_frame_period;
  xe::be<uint32_t> unknown_1C[2];
  // 0: no time sync (code 15).
  xe::be<uint32_t> time_sync;
  xe::be<uint32_t> unknown_28[5];
};
static_assert_size(X_PSCAM_TIMING_REQUEST, 0x3C);

X_PSCAM_COLOR_SETTINGS DefaultColorSettings(uint32_t set) {
  // 4D53090F's defaults (0x82F50D98).
  X_PSCAM_COLOR_SETTINGS settings = {};
  settings.flags = set;
  settings.color_mode = 1;
  settings.auto_exposure = 1;
  settings.metering_window[0] = kFixedOne / 10;
  settings.metering_window[1] = kFixedOne / 10;
  settings.metering_window[2] = kFixedOne * 8 / 10;
  settings.metering_window[3] = kFixedOne * 8 / 10;
  for (auto& gain : settings.gains) {
    gain = kFixedOne;
  }
  settings.refresh_rate = 60 * kFixedOne;
  return settings;
}

// What the title asked of the color stream with code 35, applied to the
// sensor's frame. The identity runtime turns on the window and moves it onto
// a player's face (region_enabled, region_x, region_y in pixels of the
// sensor's full 1280x960 picture from its center): the console then sends
// that 640x480 part at full resolution instead of the whole picture at half.
// The sensor here streams the whole picture at 640x480, so the window is
// its 320x240 part around the same point, scaled up twice. The runtime's
// exposure control also raises the red, green and blue gains until the face
// is bright enough; the sensor exposes itself, so they go on top. Without
// either the face detector never finds a face and Kinect ID enrollment
// never collects its samples.
struct ColorView {
  bool window = false;
  int32_t window_x = 0;
  int32_t window_y = 0;
  float gains[3] = {1.0f, 1.0f, 1.0f};

  static ColorView From(const X_PSCAM_COLOR_SETTINGS& settings) {
    ColorView view;
    view.window = settings.region_enabled == 1;
    if (view.window) {
      view.window_x = settings.region_x;
      view.window_y = settings.region_y;
    }
    for (uint32_t i = 0; i < 3; ++i) {
      if (settings.flags & (2u << i)) {
        const float gain = float(int32_t(settings.gains[i])) / kFixedOne;
        view.gains[i] = std::clamp(gain, 1.0f / 64.0f, 64.0f);
      }
    }
    return view;
  }

  bool identity() const {
    return !window && gains[0] == 1.0f && gains[1] == 1.0f &&
           gains[2] == 1.0f;
  }
};

// The sensor's GRBG Bayer frame as the title asked for it, still GRBG: each
// output pixel takes its color from the same color's samples around the
// point it shows, interpolated between the two nearest on each axis.
void ViewColorFrame(const uint8_t* in, const ColorView& view, uint8_t* out) {
  constexpr int kWidth = int(kFrameWidth);
  constexpr int kHeight = int(kFrameHeight);
  // For each output column (or row), in each of the mosaic's two phases:
  // the two source columns of that phase around the point and the weight of
  // the second.
  struct Tap {
    int a, b;
    float t;
  };
  auto make_taps = [&view](int size, int32_t offset, std::vector<Tap>* taps) {
    for (int phase = 0; phase < 2; ++phase) {
      taps[phase].resize(size);
    }
    // Full-resolution pixels from the center are half as many here.
    const float origin = size * 0.25f + offset * 0.5f;
    for (int i = 0; i < size; ++i) {
      const float source =
          view.window ? origin + (i + 0.5f) * 0.5f - 0.5f : float(i);
      for (int phase = 0; phase < 2; ++phase) {
        const int count = size / 2;
        const float position = (source - phase) * 0.5f;
        int k = int(std::floor(position));
        float t = position - float(k);
        if (k < 0) {
          k = 0;
          t = 0.0f;
        } else if (k >= count - 1) {
          k = count - 1;
          t = 0.0f;
        }
        taps[phase][i] = {phase + 2 * k, phase + 2 * std::min(k + 1, count - 1),
                          t};
      }
    }
  };
  std::vector<Tap> columns[2], rows[2];
  make_taps(kWidth, view.window_x, columns);
  make_taps(kHeight, view.window_y, rows);
  auto sample = [&](int column_phase, int row_phase, int x, int y) {
    const Tap& c = columns[column_phase][x];
    const Tap& r = rows[row_phase][y];
    const uint8_t* top = in + r.a * kWidth;
    const uint8_t* bottom = in + r.b * kWidth;
    const float upper = top[c.a] + (top[c.b] - top[c.a]) * c.t;
    const float lower = bottom[c.a] + (bottom[c.b] - bottom[c.a]) * c.t;
    return upper + (lower - upper) * r.t;
  };
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      float value;
      if ((x ^ y) & 1) {
        // Red sits on even rows at odd columns, blue on odd rows at even ones.
        value = y & 1 ? sample(0, 1, x, y) * view.gains[2]
                      : sample(1, 0, x, y) * view.gains[0];
      } else {
        // Green has a sample in both phases; both are averaged.
        value = (sample(0, 0, x, y) + sample(1, 1, x, y)) * 0.5f *
                view.gains[1];
      }
      out[y * kWidth + x] = uint8_t(std::min(value + 0.5f, 255.0f));
    }
  }
}

struct Completion {
  uint32_t request_ptr = 0;
  uint32_t routine = 0;
  X_STATUS status = X_STATUS_SUCCESS;
  uint32_t bytes = 0;
  // A settings request: color frames carry this generation once it's done,
  // and are taken with these settings from then on.
  bool sets_generation = false;
  uint8_t generation = 0;
  ColorView view;
};

class CameraService {
 public:
  explicit CameraService(KernelState* kernel_state)
      : kernel_state_(kernel_state),
        memory_(kernel_state->memory()),
        device_(kernel_state->nui()->device()) {
    if (!device_->camera_present()) {
      XELOGI("PsCamDeviceRequest: no Kinect camera");
      return;
    }
    device_->SetFrameListener([this]() { work_event_->Set(); });
    worker_ = object_ref<XHostThread>(new XHostThread(
        kernel_state, 64 * 1024, 0,
        [this]() {
          WorkerMain();
          return 0;
        },
        kernel_state->GetSystemProcess()));
    worker_->set_can_debugger_suspend(true);
    worker_->set_name("Kinect Camera");
    worker_->Create();
  }

  ~CameraService() { Stop(); }

  // Ends the title's use of the camera: queued reads and completions are
  // dropped without running their routines (the title's threads are about to
  // go), and the worker exits. False if the worker is stuck in a title's
  // completion routine and didn't exit in time; the service must then be
  // leaked, as the worker still uses it.
  bool Stop() {
    // Once only: the destructor stops it again, maybe after the device went.
    if (stopped_.exchange(true)) {
      return !worker_;
    }
    running_ = false;
    if (device_->camera_present()) {
      device_->SetFrameListener(nullptr);
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      completions_.clear();
      depth_reads_.clear();
      color_reads_.clear();
    }
    work_event_->Set();
    if (!worker_) {
      return true;
    }
    if (xe::threading::Wait(worker_->thread(), false, kStopTimeout) !=
        xe::threading::WaitResult::kSuccess) {
      XELOGE("PsCamDeviceRequest: the camera worker didn't stop within {} ms",
             kStopTimeout.count());
      return false;
    }
    worker_.reset();
    return true;
  }

  X_STATUS Request(uint32_t request_ptr) {
    if (!IsGuestRange(request_ptr, sizeof(X_PSCAM_REQUEST))) {
      return X_STATUS_INVALID_PARAMETER;
    }
    auto header = Guest<X_PSCAM_REQUEST>(request_ptr);
    const auto code = PsCamCode(uint32_t(header->code));
    if (!IsGuestRange(request_ptr, RequestSize(code))) {
      return X_STATUS_INVALID_PARAMETER;
    }
    // Only the codes the console queues (0x8014D068, 0x8014D0AC, 0x8014D124,
    // via 0x8014EC30) have a completion routine; the others answer at once
    // and never read +0x14 (code 30, 0x8014CFF8, takes +0x04..+0x10 only).
    uint32_t routine =
        CompletesAsynchronously(code) ? uint32_t(header->completion_routine)
                                      : 0;
    if (routine == kNoCompletionRoutine) {
      routine = 0;
    }
    // A value there that isn't code (a flag a title leaves in a request it
    // completes synchronously) would be run for every frame and fail.
    if (routine && routine != last_good_routine_ &&
        ((routine & 3) ||
         !kernel_state_->processor()->ResolveFunction(routine))) {
      if (!(logged_bad_routines_.fetch_or(uint64_t(1) << (uint32_t(code) & 63)) &
            (uint64_t(1) << (uint32_t(code) & 63)))) {
        XELOGW("PsCamDeviceRequest: code {} names {:08X} as its completion "
               "routine, which isn't code; completing it without one",
               uint32_t(code), routine);
      }
      routine = 0;
    }
    if (routine) {
      last_good_routine_ = routine;
    }
    LogFirst(code, request_ptr);

    if (!device_->camera_present()) {
      // Titles with optional Kinect support, such as Forza Horizon 2, ask for
      // the state and leave the camera alone when it's absent.
      if (code == PsCamCode::kGetState) {
        Guest<X_PSCAM_STATE_REQUEST>(request_ptr)->state = kStateAbsent;
        return X_STATUS_SUCCESS;
      }
      // Code 29 answers without a device too, with the status in +4
      // (0x8014CE68).
      if (code == PsCamCode::kStatus) {
        *Guest<xe::be<uint32_t>>(request_ptr + 4) =
            uint32_t(X_STATUS_DEVICE_NOT_CONNECTED);
        return X_STATUS_SUCCESS;
      }
      return X_STATUS_DEVICE_NOT_CONNECTED;
    }

    if (code == PsCamCode::kReadFrame) {
      return QueueRead(request_ptr, routine);
    }

    Completion completion;
    completion.request_ptr = request_ptr;
    completion.routine = routine;
    std::vector<Completion> cancelled;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      completion.status = Handle(code, request_ptr, completion.bytes);
      if (code == PsCamCode::kSetColorSettings &&
          XSUCCEEDED(completion.status)) {
        completion.sets_generation = true;
        completion.generation = requested_generation_;
        completion.view = ColorView::From(color_settings_[active_set_]);
      }
      if (code == PsCamCode::kStop) {
        // Reads waiting for a frame end with the stream.
        for (auto* reads : {&depth_reads_, &color_reads_}) {
          for (Completion& read : *reads) {
            read.status = X_STATUS_CANCELLED;
            cancelled.push_back(read);
          }
          reads->clear();
        }
        streaming_ = false;
        ++stop_count_;
      }
      if (!routine && cancelled.empty()) {
        return completion.status;
      }
      for (Completion& read : cancelled) {
        completions_.push_back(read);
      }
      if (routine) {
        completions_.push_back(completion);
      }
    }
    work_event_->Set();
    return routine ? X_STATUS_PENDING : completion.status;
  }

  // For the Kinect Tuner: the newest frames, if newer than the sequence
  // numbers given, which are updated. False without a camera.
  bool CopyPreview(uint32_t& depth_sequence, std::vector<uint8_t>& packed_depth,
                   uint32_t& color_sequence, std::vector<uint8_t>& bayer) {
    auto* camera = device_->camera();
    if (!camera) {
      return false;
    }
    if (uint32_t sequence =
            camera->CopyDepthFrame(depth_sequence, packed_depth)) {
      depth_sequence = sequence;
    }
    // The color frame as the camera streams it: 8-bit Bayer, or 16-bit UYVY
    // in color mode 3 (4D5308ED asks for that); the Tuner tells them apart
    // by size. None while color is stopped.
    if (uint32_t sequence = camera->CopyColorFrame(color_sequence, bayer)) {
      color_sequence = sequence;
    }
    return true;
  }

 private:
  template <typename T>
  T* Guest(uint32_t address) {
    return memory_->TranslateVirtual<T*>(address);
  }

  // The jump table at 0x8014CA90 sends these to the queue and returns
  // STATUS_PENDING.
  static bool CompletesAsynchronously(PsCamCode code) {
    switch (uint32_t(code)) {
      case 1:
      case 2:
      case 3:
      case 5:
      case 15:
      case 19:
      case 20:
      case 21:
      case 27:
      case 35:
      case 36:
      case 43:
      case 47:
        return true;
      default:
        return false;
    }
  }

  bool IsGuestRange(uint32_t address, size_t size) {
    return address && size && memory_->LookupHeap(address) &&
           memory_->LookupHeap(uint32_t(address + size - 1));
  }

  static size_t RequestSize(PsCamCode code) {
    size_t size = 0;
    switch (code) {
      case PsCamCode::kGetState:
        size = sizeof(X_PSCAM_STATE_REQUEST);
        break;
      case PsCamCode::kReadFrame:
        size = sizeof(X_PSCAM_READ_REQUEST);
        break;
      case PsCamCode::kVersion:
        size = sizeof(X_PSCAM_VERSION_REQUEST);
        break;
      case PsCamCode::kRegistration:
        size = sizeof(X_PSCAM_REGISTRATION_REQUEST);
        break;
      case PsCamCode::kDepthTable:
        size = sizeof(X_PSCAM_DEPTH_TABLE_REQUEST);
        break;
      case PsCamCode::kTiming:
        size = sizeof(X_PSCAM_TIMING_REQUEST);
        break;
      case PsCamCode::kDepthPacked:
        size = sizeof(X_PSCAM_DEPTH_PACKED_REQUEST);
        break;
      case PsCamCode::kStart:
        size = sizeof(X_PSCAM_START_REQUEST);
        break;
      case PsCamCode::kStats:
        size = util::kinect_stats::kCode8RequestBytes;
        break;
      case PsCamCode::kStatus:
        size = 8;
        break;
      case PsCamCode::kStatBlocks:
        size = util::kinect_stats::kCode37RequestBytes;
        break;
      case PsCamCode::kGetModes:
        size = sizeof(X_PSCAM_MODES_REQUEST);
        break;
      case PsCamCode::kUnpackDepth:
        size = sizeof(X_PSCAM_UNPACK_DEPTH_REQUEST);
        break;
      case PsCamCode::kSetColorSettings:
      case PsCamCode::kGetColorSettings:
        size = sizeof(X_PSCAM_COLOR_SETTINGS_REQUEST);
        break;
      case PsCamCode::kApplyDepthCalibration:
      case PsCamCode::kLoadedDepthCalibration:
        size = 4 + NUIController::kDepthCalibrationBytes;
        break;
      default:
        break;
    }
    return std::max(size, sizeof(X_PSCAM_REQUEST));
  }

  void LogFirst(PsCamCode code, uint32_t request_ptr) {
    const uint32_t bit = uint32_t(code);
    if (bit >= 64 || (logged_codes_.fetch_or(uint64_t(1) << bit) &
                      (uint64_t(1) << bit))) {
      return;
    }
    const auto* words = Guest<xe::be<uint32_t>>(request_ptr);
    XELOGI("PsCamDeviceRequest: first code {} at {:08X}: {:08X} {:08X} "
           "{:08X} {:08X} {:08X} {:08X} {:08X} {:08X}",
           bit, request_ptr, uint32_t(words[0]), uint32_t(words[1]),
           uint32_t(words[2]), uint32_t(words[3]), uint32_t(words[4]),
           uint32_t(words[5]), uint32_t(words[6]), uint32_t(words[7]));
  }

  X_STATUS QueueRead(uint32_t request_ptr, uint32_t routine) {
    auto read = Guest<X_PSCAM_READ_REQUEST>(request_ptr);
    const uint32_t stream = read->stream;
    const uint32_t info_ptr = read->frame_info_ptr;
    if (!routine || (stream != kStreamDepth && stream != kStreamColor) ||
        (info_ptr && !IsGuestRange(info_ptr, sizeof(X_PSCAM_FRAME_INFO)))) {
      return X_STATUS_INVALID_PARAMETER;
    }
    Completion completion;
    completion.request_ptr = request_ptr;
    completion.routine = routine;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      streaming_ = true;
      (stream == kStreamDepth ? depth_reads_ : color_reads_)
          .push_back(completion);
    }
    work_event_->Set();
    return X_STATUS_PENDING;
  }

  // Expects mutex_ held.
  X_STATUS Handle(PsCamCode code, uint32_t request_ptr, uint32_t& bytes) {
    switch (code) {
      case PsCamCode::kGetState:
        Guest<X_PSCAM_STATE_REQUEST>(request_ptr)->state =
            streaming_ ? kStateStreaming : kStateReady;
        return X_STATUS_SUCCESS;
      case PsCamCode::kStop:
      case PsCamCode::kTimeSync:
        return X_STATUS_SUCCESS;
      case PsCamCode::kStartBayer:
      case PsCamCode::kStart: {
        // 0x80150438: depth mode 3 and the color mode, whose register list
        // picks the color format (0x801502E4).
        const uint32_t mode =
            code == PsCamCode::kStart
                ? uint32_t(Guest<X_PSCAM_START_REQUEST>(request_ptr)->color_mode)
                : kernel::util::kKinectColorModeBayer;
        // The camera keeps its mode across titles: always ask, it does
        // nothing when the mode is already set. The mode code 18 reports is
        // the one the camera streams, as the console keeps ctx+516 only
        // when the start goes through.
        auto* camera = device_->camera();
        if (!camera->SetColorMode(mode)) {
          XELOGW("PsCamDeviceRequest: the camera can't stream color mode {}",
                 mode);
        }
        color_mode_ = camera->color_mode();
        return X_STATUS_SUCCESS;
      }
      case PsCamCode::kStatus:
        // ctx+20: the specials and the warm-up set it, briefly; Kixenia has
        // neither, so it reads 0.
        *Guest<xe::be<uint32_t>>(request_ptr + 4) = 0;
        return X_STATUS_SUCCESS;
      case PsCamCode::kStats:
        util::kinect_stats::WriteCode8(Stats(), Guest<uint8_t>(request_ptr));
        return X_STATUS_SUCCESS;
      case PsCamCode::kStatBlocks:
        util::kinect_stats::WriteCode37(
            util::kinect_stats::ContextImage(Stats()),
            Guest<uint8_t>(request_ptr),
            util::kinect_stats::kCode37RequestBytes);
        return X_STATUS_SUCCESS;
      case PsCamCode::kGetModes: {
        auto modes = Guest<X_PSCAM_MODES_REQUEST>(request_ptr);
        modes->color_mode = color_mode_;
        modes->depth_mode = 3;
        return X_STATUS_SUCCESS;
      }
      case PsCamCode::kDepthPacked:
        // 0x8014CC6C: the word as it comes, no check.
        depth_packed_ = Guest<X_PSCAM_DEPTH_PACKED_REQUEST>(request_ptr)->packed;
        return X_STATUS_SUCCESS;
      case PsCamCode::kUnpackDepth:
        return UnpackTitleDepth(request_ptr);
      case PsCamCode::kVersion: {
        // The camera's own version, or a Kinect 1473's when it wasn't read.
        // The console fails the code with 0xC00000A3 until GM 0x80 is
        // answered (ctx+5004); here a version is always there.
        namespace kv = kernel::util::kinect_version;
        const auto& calibration = device_->camera()->calibration();
        kv::FirmwareVersion firmware = kv::DefaultFirmwareVersion();
        if (calibration.has_firmware_version) {
          std::memcpy(firmware.data(), calibration.firmware_version.data(),
                      firmware.size());
        }
        const auto reply = kv::PsCamVersionReply(firmware);
        auto version = Guest<X_PSCAM_VERSION_REQUEST>(request_ptr);
        std::memcpy(&version->major, reply.data(), reply.size());
        return X_STATUS_SUCCESS;
      }
      case PsCamCode::kRegistration:
        WriteRegistration(request_ptr);
        return X_STATUS_SUCCESS;
      case PsCamCode::kDepthTable:
        return WriteDepthTable(request_ptr);
      case PsCamCode::kTiming: {
        auto timing = Guest<X_PSCAM_TIMING_REQUEST>(request_ptr);
        timing->depth_frame_period = kFramePeriodMicroseconds;
        std::memset(timing->unknown_08, 0, sizeof(timing->unknown_08));
        timing->color_frame_period = kFramePeriodMicroseconds;
        std::memset(timing->unknown_1C, 0, sizeof(timing->unknown_1C));
        timing->time_sync = 0;
        std::memset(timing->unknown_28, 0, sizeof(timing->unknown_28));
        return X_STATUS_SUCCESS;
      }
      case PsCamCode::kSetColorSettings: {
        // Kept for code 36. The sensor keeps its own automatic exposure and
        // white balance, which is what titles ask for.
        auto request = Guest<X_PSCAM_COLOR_SETTINGS_REQUEST>(request_ptr);
        active_set_ = request->settings.flags & kSettingsIdentity ? 1 : 0;
        color_settings_[active_set_] = request->settings;
        request->settings_generation = ++requested_generation_;
        return X_STATUS_SUCCESS;
      }
      case PsCamCode::kGetColorSettings: {
        // The set sent last; values the title didn't set read as the
        // defaults, with neutral gains and nothing measured.
        X_PSCAM_COLOR_SETTINGS& settings =
            Guest<X_PSCAM_COLOR_SETTINGS_REQUEST>(request_ptr)->settings;
        settings = color_settings_[active_set_];
        if (!(settings.flags & kSettingsHasGains)) {
          for (auto& gain : settings.gains) {
            gain = kFixedOne;
          }
        }
        settings.measured = 0;
        return X_STATUS_SUCCESS;
      }
      case PsCamCode::kSensorDepthCorrection: {
        // As the kernel keeps them: a scale outside 0.5 to 1.5 reads as 1
        // with no offset.
        const auto& calibration = device_->camera()->calibration();
        float scale = calibration.depth_scale;
        float offset = calibration.depth_offset;
        util::DepthTableSaneScale(scale, offset);
        auto words = Guest<xe::be<float>>(request_ptr);
        words[1] = scale;
        words[2] = offset;
        return X_STATUS_SUCCESS;
      }
      case PsCamCode::kApplyDepthCalibration: {
        std::array<uint8_t, NUIController::kDepthCalibrationBytes> data;
        std::memcpy(data.data(), Guest<uint8_t>(request_ptr + 4),
                    data.size());
        kernel_state_->nui()->ApplyDepthCalibration(data);
        return X_STATUS_SUCCESS;
      }
      case PsCamCode::kLoadedDepthCalibration: {
        const auto data =
            kernel_state_->nui()->GetLoadedDepthCalibrationBytes();
        std::memcpy(Guest<uint8_t>(request_ptr + 4), data.data(),
                    data.size());
        return X_STATUS_SUCCESS;
      }
      default:
        // The table's default entry (0x8014D180).
        XELOGW("PsCamDeviceRequest: unsupported code {}", uint32_t(code));
        return X_STATUS_INVALID_DEVICE_REQUEST;
    }
  }

  void WriteRegistration(uint32_t request_ptr) {
    const auto& calibration = device_->camera()->calibration();
    auto request = Guest<X_PSCAM_REGISTRATION_REQUEST>(request_ptr);
    static_assert(sizeof(request->registration) ==
                  sizeof(calibration.registration));
    for (size_t i = 0; i < xe::countof(request->registration); ++i) {
      // The camera sends the record little-endian.
      request->registration[i] =
          xe::load<uint32_t>(calibration.registration.data() + i * 4);
    }
    request->reference_distance = calibration.reference_distance;
    request->reference_pixel_size = calibration.reference_pixel_size;
    request->frame_width = uint16_t(kFrameWidth);
    request->shift_to_depth_pixel_const = kShiftToDepthPixelConst;
    request->shift_to_depth_const_offset = kShiftToDepthConstOffset;
    request->dcmos_rcmos_distance = calibration.dcmos_rcmos_distance;
  }

  X_STATUS WriteDepthTable(uint32_t request_ptr) {
    auto request = Guest<X_PSCAM_DEPTH_TABLE_REQUEST>(request_ptr);
    const uint32_t table_ptr = request->table_ptr;
    if (!table_ptr || request->entry_count != util::kDepthTableEntries ||
        !IsGuestRange(table_ptr,
                      util::kDepthTableEntries * sizeof(uint16_t))) {
      return X_STATUS_INVALID_PARAMETER;
    }
    const auto values = util::BuildDepthTable(DepthTableParams());
    auto table = Guest<xe::be<uint16_t>>(table_ptr);
    for (uint32_t raw = 0; raw < util::kDepthTableEntries; ++raw) {
      table[raw] = values[raw];
    }
    // Kept only once the table is written (0x8014D040).
    depth_table_mode_ = request->table_mode;
    return X_STATUS_SUCCESS;
  }

  util::DepthTableParams DepthTableParams() const {
    const auto& calibration = device_->camera()->calibration();
    util::DepthTableParams params;
    params.dcmos_emitter_distance = calibration.dcmos_emitter_distance;
    params.reference_distance = calibration.reference_distance;
    params.reference_pixel_size = calibration.reference_pixel_size;
    params.const_shift = calibration.const_shift;
    params.sensor_scale = calibration.depth_scale;
    params.sensor_offset = calibration.depth_offset;
    const auto field = kernel_state_->nui()->GetLoadedDepthCalibration();
    params.field_scale = std::bit_cast<float>(field[0]);
    params.field_offset = std::bit_cast<float>(field[1]);
    return params;
  }

  // The kernel's own table (0x8014DDD8, ctx+804): entries 0 to 2047 of the
  // one code 24 hands out, built from the same calibration. Built per use,
  // by the title's thread (code 30) and the worker alike.
  std::vector<uint16_t> KernelDepthTable() const {
    auto values = util::BuildDepthTable(DepthTableParams());
    values.resize(util::kinect_depth_output::kKernelTableEntries);
    return values;
  }

  // The counters codes 8 and 37 hand out: the reads completed here, the
  // camera's packet counts.
  util::kinect_stats::Stats Stats() const {
    const auto packets = device_->camera()->packet_stats();
    util::kinect_stats::Stats stats;
    stats.depth.delivered = depth_delivered_.load();
    stats.color.delivered = color_delivered_.load();
    // The kernel counts as starts only the frames that took a title's
    // buffer (0x8014F8C0), the others as having none (0x8014D724). Here a
    // frame takes a buffer when it is handed to a read: the rest of the
    // starts the parser saw had none.
    auto split = [](uint32_t starts, uint32_t delivered,
                    util::kinect_stats::StreamStats& s) {
      s.starts = delivered;
      s.no_buffer = starts > delivered ? starts - delivered : 0;
    };
    split(packets.depth_starts, stats.depth.delivered, stats.depth);
    split(packets.color_starts, stats.color.delivered, stats.color);
    stats.depth.middles = packets.depth_middles;
    stats.depth.ends = packets.depth_ends;
    stats.color.middles = packets.color_middles;
    stats.color.ends = packets.color_ends;
    stats.out_of_sync = packets.out_of_sync;
    stats.overflows = packets.overflows;
    stats.restarts = packets.restarts;
    return stats;
  }

  // Code 30 (0x80151748): unpacks a frame from the title's memory.
  X_STATUS UnpackTitleDepth(uint32_t request_ptr) {
    namespace out = util::kinect_depth_output;
    auto request = Guest<X_PSCAM_UNPACK_DEPTH_REQUEST>(request_ptr);
    const uint32_t source = request->source_ptr;
    const uint32_t source_length = request->source_length;
    const uint32_t destination = request->destination_ptr;
    const uint32_t length_ptr = request->length_ptr;
    if (!IsGuestRange(length_ptr, 4)) {
      return X_STATUS_INVALID_PARAMETER;
    }
    auto length_word = Guest<xe::be<uint32_t>>(length_ptr);
    uint32_t length = *length_word;
    // The checks come first; the buffers are read only when they pass.
    if (length >= out::kUnpackedBytes && source_length == out::kPackedBytes &&
        (!IsGuestRange(source, out::kPackedBytes) ||
         !IsGuestRange(destination, out::kUnpackedBytes))) {
      return X_STATUS_INVALID_PARAMETER;
    }
    const auto table = KernelDepthTable();
    const uint32_t status = out::UnpackCall(
        Guest<uint8_t>(source), source_length, Guest<uint8_t>(destination),
        &length, depth_table_mode_.load(), table.data());
    *length_word = length;
    return X_STATUS(status);
  }

  // Completes a read with the newest frame of its stream; false when there's
  // no newer frame yet.
  bool CompleteRead(Completion read, bool depth) {
    auto* camera = device_->camera();
    uint32_t& last = depth ? depth_sequence_ : color_sequence_;
    const uint32_t sequence = depth ? camera->CopyDepthFrame(last, frame_)
                                    : camera->CopyColorFrame(last, frame_);
    if (!sequence) {
      return false;
    }
    last = sequence;
    auto request = Guest<X_PSCAM_READ_REQUEST>(read.request_ptr);
    namespace out = util::kinect_depth_output;
    // Depth stays packed when the title asked for it with code 33.
    const bool unpack = depth && out::KernelUnpacks(depth_packed_.load());
    // Color comes as the camera streams it: 8-bit Bayer, or 16-bit UYVY in
    // color mode 3.
    const uint32_t bytes =
        depth ? (unpack ? out::kUnpackedBytes : out::kPackedBytes)
              : uint32_t(frame_.size());
    const uint32_t buffer = request->buffer_ptr;
    if (request->buffer_size < bytes || !IsGuestRange(buffer, bytes)) {
      read.status = X_STATUS_INVALID_PARAMETER;
      Complete(read);
      return true;
    }
    // Through the virtual view, as the title's own stores would: telling the
    // memory watches made 4D5308C9 lose the floor it had found.
    if (depth) {
      Record();
      if (unpack) {
        uint32_t length = out::kUnpackedBytes;
        const auto table = KernelDepthTable();
        out::UnpackCall(frame_.data(), uint32_t(frame_.size()),
                        Guest<uint8_t>(buffer), &length,
                        depth_table_mode_.load(), table.data());
      } else {
        std::memcpy(Guest<uint8_t>(buffer), frame_.data(), out::kPackedBytes);
      }
    } else {
      // Recordings hold Bayer frames.
      if (!cvars::kinect_record_path.empty() &&
          frame_.size() == kColorFrameBytes) {
        record_color_ = frame_;
      }
      ColorView view;
      {
        std::lock_guard<std::mutex> lock(view_mutex_);
        view = view_;
      }
      // The window and the gains are applied to Bayer frames only.
      if (view.identity() || bytes != kColorFrameBytes) {
        std::memcpy(Guest<uint8_t>(buffer), frame_.data(), bytes);
      } else {
        // Built aside: the title's buffer is read while it is written.
        viewed_.resize(bytes);
        ViewColorFrame(frame_.data(), view, viewed_.data());
        std::memcpy(Guest<uint8_t>(buffer), viewed_.data(), bytes);
      }
      request->settings_generation = settings_generation_;
    }
    if (const uint32_t info_ptr = request->frame_info_ptr) {
      auto info = Guest<X_PSCAM_FRAME_INFO>(info_ptr);
      info->sequence = sequence;
      info->time_ms = Clock::QueryGuestUptimeMillis();
    }
    if (!(depth ? logged_depth_ : logged_color_)) {
      (depth ? logged_depth_ : logged_color_) = true;
      XELOGI("PsCamDeviceRequest: first {} frame {} to {:08X}",
             depth ? "depth" : "color", sequence, buffer);
    }
    read.bytes = bytes;
    ++(depth ? depth_delivered_ : color_delivered_);
    Complete(read);
    return true;
  }

  // The depth frame in frame_ with the latest color frame, to
  // kinect_record_path; from the first color frame on, as playback wants both.
  void Record() {
    if (cvars::kinect_record_path.empty() || record_color_.empty() ||
        record_failed_) {
      return;
    }
    const std::filesystem::path& directory = cvars::kinect_record_path;
    if (!record_index_) {
      std::error_code error;
      std::filesystem::create_directories(directory, error);
      if (!hid::kinect::WriteRecordingCalibration(
              directory, device_->camera()->calibration())) {
        XELOGE("PsCamDeviceRequest: can't record to {}",
               xe::strip_pii(xe::path_to_utf8(directory)));
        record_failed_ = true;
        return;
      }
      XELOGI("PsCamDeviceRequest: recording to {}",
             xe::strip_pii(xe::path_to_utf8(directory)));
    }
    if (!hid::kinect::WriteRecordingFrame(directory, record_index_, frame_,
                                          record_color_)) {
      record_failed_ = true;
      return;
    }
    ++record_index_;
  }

  // Runs the completion routine on the worker, which doesn't read the
  // request: the title may reuse it.
  void Complete(const Completion& completion) {
    // Once stopped, the title's threads are going: none of its code runs.
    if (completion.routine && running_) {
      uint64_t args[] = {completion.request_ptr,
                         uint32_t(completion.status), completion.bytes};
      kernel_state_->processor()->Execute(worker_->thread_state(),
                                          completion.routine, args,
                                          xe::countof(args));
    }
    if (completion.sets_generation) {
      {
        std::lock_guard<std::mutex> lock(view_mutex_);
        if (completion.view.window != view_.window) {
          XELOGI("Kinect: color window {} at {}, {}",
                 completion.view.window ? "on" : "off",
                 completion.view.window_x, completion.view.window_y);
        }
        view_ = completion.view;
      }
      settings_generation_ = completion.generation;
    }
  }

  void WorkerMain() {
    while (running_) {
      xe::threading::Wait(work_event_.get(), false,
                          std::chrono::milliseconds(10));
      std::deque<Completion> completions;
      Completion depth_read, color_read;
      uint32_t stop_count;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        completions.swap(completions_);
        // Taken out of the queues so that a stop can't cancel them meanwhile.
        if (!depth_reads_.empty()) {
          depth_read = depth_reads_.front();
          depth_reads_.pop_front();
        }
        if (!color_reads_.empty()) {
          color_read = color_reads_.front();
          color_reads_.pop_front();
        }
        stop_count = stop_count_;
      }
      for (const Completion& completion : completions) {
        Complete(completion);
      }
      // Stopped meanwhile: the title's buffers are going.
      if (!running_) {
        break;
      }
      for (bool depth : {true, false}) {
        Completion& read = depth ? depth_read : color_read;
        if (!read.request_ptr || CompleteRead(read, depth)) {
          continue;
        }
        // No new frame yet: back in front, unless streaming stopped meanwhile.
        bool cancelled;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          cancelled = stop_count != stop_count_;
          if (!cancelled) {
            (depth ? depth_reads_ : color_reads_).push_front(read);
          }
        }
        if (cancelled) {
          read.status = X_STATUS_CANCELLED;
          Complete(read);
        }
      }
    }
  }

  KernelState* kernel_state_;
  Memory* memory_;
  kinect::KinectDevice* device_;
  std::unique_ptr<xe::threading::Event> work_event_ =
      xe::threading::Event::CreateAutoResetEvent(false);
  object_ref<XHostThread> worker_;
  std::atomic<bool> running_ = true;
  std::atomic<bool> stopped_ = false;

  std::mutex mutex_;
  std::deque<Completion> completions_;
  std::deque<Completion> depth_reads_;
  std::deque<Completion> color_reads_;
  bool streaming_ = false;
  uint32_t stop_count_ = 0;
  uint8_t requested_generation_ = 0;
  std::array<X_PSCAM_COLOR_SETTINGS, 2> color_settings_ = {
      DefaultColorSettings(kSettingsPlay),
      DefaultColorSettings(kSettingsIdentity)};
  uint32_t active_set_ = 0;

  // Worker only.
  uint32_t depth_sequence_ = 0;
  // Code 33's flag (ctx+7664) and code 24's table mode (ctx+800); both 0 at
  // the start, as the console clears them (0x80150838). Set by the title's
  // thread, read by the worker.
  std::atomic<uint32_t> depth_packed_ = 0;
  std::atomic<uint32_t> depth_table_mode_ = 0;
  // Reads completed with a frame (ctx+4904, +4944).
  std::atomic<uint32_t> depth_delivered_ = 0;
  std::atomic<uint32_t> color_delivered_ = 0;
  // Codes 1 and 27's color mode (ctx+516); the camera opens in Bayer.
  uint32_t color_mode_ = kernel::util::kKinectColorModeBayer;
  uint32_t color_sequence_ = 0;
  std::vector<uint8_t> frame_;
  std::vector<uint8_t> record_color_;
  uint32_t record_index_ = 0;
  bool record_failed_ = false;
  bool logged_depth_ = false;
  bool logged_color_ = false;

  std::atomic<uint8_t> settings_generation_ = 0;
  // The settings color frames are taken with, from the last completed 35.
  std::mutex view_mutex_;
  ColorView view_;
  std::vector<uint8_t> viewed_;
  std::atomic<uint64_t> logged_codes_ = 0;
  std::atomic<uint64_t> logged_bad_routines_ = 0;
  // The last completion routine found to be code; titles pass the same one
  // with every read.
  std::atomic<uint32_t> last_good_routine_ = 0;
};

std::mutex camera_service_mutex;
// Shared with requests in flight, so that a stop doesn't free the service
// under them.
std::shared_ptr<CameraService> camera_service;
// Set once the title's camera use ends, until the next title's kernel opens
// it again: a late request from a title thread must not start a new service.
bool camera_service_closed = false;

std::shared_ptr<CameraService> GetCameraService() {
  std::lock_guard<std::mutex> lock(camera_service_mutex);
  if (!camera_service && !camera_service_closed) {
    camera_service = std::make_shared<CameraService>(kernel_state());
  }
  return camera_service;
}

}  // namespace

void ShutdownCameraService() {
  std::shared_ptr<CameraService> service;
  {
    std::lock_guard<std::mutex> lock(camera_service_mutex);
    camera_service_closed = true;
    service = std::move(camera_service);
  }
  // Stopped unlocked: its worker may be completing a request.
  if (service && !service->Stop()) {
    // The worker still runs in it; leaking beats freeing it under the worker
    // or waiting forever.
    new std::shared_ptr<CameraService>(std::move(service));
  }
}

void OpenCameraService() {
  std::lock_guard<std::mutex> lock(camera_service_mutex);
  camera_service_closed = false;
}

bool CopyKinectCameraPreview(uint32_t& depth_sequence,
                             std::vector<uint8_t>& packed_depth,
                             uint32_t& color_sequence,
                             std::vector<uint8_t>& bayer) {
  const auto service = GetCameraService();
  return service && service->CopyPreview(depth_sequence, packed_depth,
                                         color_sequence, bayer);
}

dword_result_t PsCamDeviceRequest_entry(dword_t request_ptr) {
  if (!request_ptr) {
    return X_STATUS_INVALID_PARAMETER;
  }
  const auto service = GetCameraService();
  if (!service) {
    return X_STATUS_DEVICE_NOT_CONNECTED;
  }
  return service->Request(request_ptr);
}
DECLARE_XBOXKRNL_EXPORT1(PsCamDeviceRequest, kNone, kImplemented);

}  // namespace xboxkrnl
}  // namespace kernel
}  // namespace xe

DECLARE_XBOXKRNL_EMPTY_REGISTER_EXPORTS(PsCam);
