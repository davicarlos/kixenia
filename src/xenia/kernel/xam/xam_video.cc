/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xam/xam_private.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_video.h"

DEFINE_bool(enable_3d_mode, false,
            "Enables usage of stereoscopic mode in titles.", "Video");

namespace xe {
namespace kernel {
namespace xam {

enum X_VIDEO_CAPABILITIES : uint32_t {
  X_VIDEO_ENABLE_STEREOSCOPIC_3D_MODE = 0x1,
  X_VIDEO_ENABLE_STEREOSCOPIC_720P_60HZ_MODE = 0x10
};

void XGetVideoMode_entry(pointer_t<X_VIDEO_MODE> video_mode) {
  // TODO(benvanik): actually check to see if these are the same.
  xboxkrnl::VdQueryVideoMode(video_mode, false);
}
DECLARE_XAM_EXPORT1(XGetVideoMode, kVideo, kSketchy);

// xam 17559, 0x816FB0D8: only a branch to the xboxkrnl!VdQueryVideoFlags
// import thunk (0x81A73174).
dword_result_t XGetVideoFlags_entry() { return xboxkrnl::VdQueryVideoFlags(); }
DECLARE_XAM_EXPORT1(XGetVideoFlags, kVideo, kImplemented);

// xam 17559, 0x816FB280: ExGetXConfigSetting(SECURED, AV_REGION, &v, 4) and
// (v >> 8) & 0xFF, or 0 when the read fails.
dword_result_t XGetVideoStandard_entry() {
  const uint32_t av_region = kernel_state()->xconfig()->ReadSetting<uint32_t>(
      XCONFIG_SECURED_CATEGORY, XCONFIG_SECURED_AV_REGION);
  return (av_region >> 8) & 0xFF;
}
DECLARE_XAM_EXPORT1(XGetVideoStandard, kVideo, kImplemented);

// Read in xam 17559 (export 1184, 0x816FB170): the TV's diagonal in cm kept in
// the console settings (category 7, setting 0x0D, 16 bits) when it is not 0.
// With 0 it asks VdGetDisplayDiscoveryData (a kernel export newer than the one
// that was read here) for the monitor's EDID and returns the diagonal of its
// maximum image size, sqrt(width^2 + height^2) from the bytes 0x15 and 0x16, or
// 0 when there is none. No monitor data is kept here, so 0 is what follows.
dword_result_t XGetDisplaySize_entry() {
  uint16_t diagonal_cm = 0;
  kernel_state()->xconfig()->ReadSetting(
      XCONFIG_CONSOLE_CATEGORY,
      XCONFIG_CONSOLE_CATEGORY_ENTRIES::XCONFIG_CONSOLE_TV_DIAGONAL_SIZE_IN_CM,
      &diagonal_cm);
  return xe::byte_swap(diagonal_cm);
}
DECLARE_XAM_EXPORT1(XGetDisplaySize, kVideo, kSketchy);

dword_result_t XGetVideoCapabilities_entry() {
  uint32_t capabilities = 0;

  if (cvars::enable_3d_mode) {
    capabilities =
        static_cast<uint32_t>(
            X_VIDEO_CAPABILITIES::X_VIDEO_ENABLE_STEREOSCOPIC_3D_MODE) |
        static_cast<uint32_t>(
            X_VIDEO_CAPABILITIES::X_VIDEO_ENABLE_STEREOSCOPIC_720P_60HZ_MODE);
  }

  return capabilities;
}
DECLARE_XAM_EXPORT1(XGetVideoCapabilities, kVideo, kStub);

}  // namespace xam
}  // namespace kernel
}  // namespace xe

DECLARE_XAM_EMPTY_REGISTER_EXPORTS(Video);
