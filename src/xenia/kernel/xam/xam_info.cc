/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <atomic>
#include <mutex>
#include <vector>
#include <thread>

#include "xenia/base/clock.h"
#include "xenia/base/cvar.h"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/string_util.h"
#include "xenia/base/threading.h"
#include "xenia/base/utf8.h"
#include "xenia/emulator.h"
#include "xenia/kernel/guest_scheduler.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/title_id_utils.h"
#include "xenia/kernel/user_module.h"
#include "xenia/kernel/util/extra_av_codecs.h"
#include "xenia/kernel/util/feature_enabled.h"
#include "xenia/kernel/util/last_action_press.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/util/wait_timeout.h"
#include "xenia/kernel/xam/xam.h"
#include "xenia/kernel/xam/xam_module.h"
#include "xenia/kernel/xam/xam_private.h"
#include "xenia/kernel/xam/xam_ui.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_error.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_memory.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_modules.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_rtl.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_threading.h"
#include "xenia/kernel/xconfig.h"
#include "xenia/kernel/xenumerator.h"
#include "xenia/kernel/xthread.h"
#include "xenia/ui/windowed_app_context.h"
#include "xenia/vfs/devices/host_path_device.h"
#include "xenia/vfs/devices/host_path_entry.h"
#include "xenia/xbox.h"

#include "third_party/fmt/include/fmt/format.h"
#include "third_party/fmt/include/fmt/xchar.h"

DECLARE_path(avatar_asset_package);

DEFINE_path(system_update_path, "",
            "The folder of an extracted Xbox 360 system update ($SystemUpdate: "
            "dash.xex, AvatarEditor.xex, dash.ExtraAVCodecs.xex...), where "
            "system images titles ask for are looked up, as the console looks "
            "in its system update cache. Empty: the folder of "
            "avatar_asset_package.",
            "General");

DEFINE_int32(avpack, 8,
             "Video modes\n"
             " 0 = PAL-60 Component (SD)\n"
             " 1 = Unused\n"
             " 2 = PAL-60 SCART\n"
             " 3 = 480p Component (HD)\n"
             " 4 = HDMI+A\n"
             " 5 = PAL-60 Composite/S-Video\n"
             " 6 = VGA\n"
             " 7 = TV PAL-60\n"
             " 8 = HDMI (default)",
             "Video");
DEFINE_bool(staging_mode, 0,
            "Enables preview mode in dashboards to render debug information.",
            "Kernel");

DEFINE_bool(in_process_title_relaunch, true,
            "Handle title-to-title launches in-process via full "
            "Shutdown/Setup cycle instead of spawning a new emulator process.",
            "Kernel");

namespace xe {
namespace kernel {
namespace xam {

// https://github.com/tpn/winsdk-10/blob/master/Include/10.0.14393.0/km/wdm.h#L15539
typedef enum _MODE { KernelMode, UserMode, MaximumMode } MODE;

dword_result_t XamFeatureEnabled_entry(dword_t feature) {
  return util::FeatureEnabled(feature);
}
DECLARE_XAM_EXPORT1(XamFeatureEnabled, kNone, kImplemented);

dword_result_t XamGetStagingMode_entry() { return cvars::staging_mode; }
DECLARE_XAM_EXPORT1(XamGetStagingMode, kNone, kStub);

// Empty stub schema binary.
uint8_t schema_bin[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00,
    0x00, 0x2C, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x2C, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18,
};

dword_result_t XamGetOnlineSchema_entry() {
  static uint32_t schema_guest = 0;

  if (!schema_guest) {
    schema_guest =
        kernel_state()->memory()->SystemHeapAlloc(8 + sizeof(schema_bin));
    auto schema = kernel_state()->memory()->TranslateVirtual(schema_guest);
    std::memcpy(schema + 8, schema_bin, sizeof(schema_bin));
    xe::store_and_swap<uint32_t>(schema + 0, schema_guest + 8);
    xe::store_and_swap<uint32_t>(schema + 4, sizeof(schema_bin));
  }

  // return pointer to the schema ptr/schema size struct
  return schema_guest;
}
DECLARE_XAM_EXPORT1(XamGetOnlineSchema, kNone, kImplemented);

dword_result_t XamQueryLiveHiveA_entry(
    lpstring_t feature_name, lpstring_t value_ptr, dword_t value_buffer_size,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  // See Netplay, create shared function for both XamQueryLiveHiveA and
  // XamGetLiveHiveValueA
  X_RESULT extended_error = 0x80151802;  // X_ONLINE_E_LOGON_NOT_LOGGED_ON
  if (!feature_name || !value_ptr || !value_buffer_size) {
    extended_error = X_E_INVALIDARG;
  }

  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediateEx(
        overlapped_ptr, X_STATUS_SUCCESS, extended_error, 0);
    return X_E_PENDING;
  } else {
    return extended_error;
  }
}
DECLARE_XAM_EXPORT1(XamQueryLiveHiveA, kMisc, kStub);

dword_result_t XamGetLiveHiveValueA_entry(
    lpstring_t feature_name, lpstring_t value_ptr, dword_t value_buffer_size,
    int_t unk, pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  // See Netplay
  X_RESULT result = 0x80151802;  // X_ONLINE_E_LOGON_NOT_LOGGED_ON
  if (!feature_name || !value_ptr || !value_buffer_size) {
    result = X_E_INVALIDARG;
  }

  auto thread = kernel::XThread::GetCurrentThread();
  auto ctx = thread->thread_state()->context();
  auto type = xboxkrnl::xeKeGetCurrentProcessType(ctx);
  if (unk == -1 && kernel_state()->emulator()->title_id() == kDashboardID &&
      type == 2) {
    return XamQueryLiveHiveA_entry(feature_name, value_ptr, value_buffer_size,
                                   overlapped_ptr);
  }

  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr, result);
    return X_ERROR_IO_PENDING;
  } else {
    return result;
  }
}
DECLARE_XAM_EXPORT1(XamGetLiveHiveValueA, kMisc, kStub);

dword_result_t XamQueryLiveHiveW_entry(
    lpu16string_t feature_name, lpu16string_t value_ptr,
    dword_t value_buffer_size, pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  // See Netplay, create shared function for both XamQueryLiveHiveW and
  // XamGetLiveHiveValueW
  X_RESULT extended_error = 0x80151802;  // X_ONLINE_E_LOGON_NOT_LOGGED_ON
  if (!feature_name || !value_ptr || !value_buffer_size) {
    extended_error = X_E_INVALIDARG;
  }

  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediateEx(
        overlapped_ptr, X_STATUS_SUCCESS, extended_error, 0);
    return X_E_PENDING;
  } else {
    return extended_error;
  }
}
DECLARE_XAM_EXPORT1(XamQueryLiveHiveW, kMisc, kStub);

dword_result_t XamGetLiveHiveValueW_entry(
    lpu16string_t feature_name, lpu16string_t value_ptr,
    dword_t value_buffer_size, int_t unk,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  // See Netplay
  X_RESULT result = 0x80151802;  // X_ONLINE_E_LOGON_NOT_LOGGED_ON
  if (!feature_name || !value_ptr || !value_buffer_size) {
    result = X_E_INVALIDARG;
  }

  auto thread = kernel::XThread::GetCurrentThread();
  auto ctx = thread->thread_state()->context();
  auto type = xboxkrnl::xeKeGetCurrentProcessType(ctx);
  if (unk == -1 && kernel_state()->emulator()->title_id() == kDashboardID &&
      type == 2) {
    return XamQueryLiveHiveW_entry(feature_name, value_ptr, value_buffer_size,
                                   overlapped_ptr);
  }

  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr, result);
    return X_ERROR_IO_PENDING;
  } else {
    return result;
  }
}
DECLARE_XAM_EXPORT1(XamGetLiveHiveValueW, kMisc, kStub);

dword_result_t keXamBuildResourceLocator(uint64_t module,
                                         const std::u16string& container,
                                         const std::u16string& resource,
                                         lpvoid_t buffer_ptr,
                                         uint32_t buffer_count) {
  std::u16string path;
  if (!module) {
    path = fmt::format(u"file://media:/{}.xzp#{}", container, resource);
    XELOGD(
        "XamBuildResourceLocator({0}) returning locator to local file {0}.xzp",
        xe::to_utf8(container));
  } else {
    path = fmt::format(u"section://{:X},{}#{}", (uint32_t)module, container,
                       resource);
  }
  // As xam 17559 does (0x816C8A48): an empty buffer (a size of 0) is E_FAIL.
  if (!buffer_ptr || !buffer_count) {
    return X_E_FAIL;
  }
  xe::string_util::copy_and_swap_truncating(buffer_ptr.as<char16_t*>(), path,
                                            buffer_count);
  return 0;
}

// A NULL string is the empty one, as xam uses an empty string (0x815F4A30)
// for a missing resource.
static std::u16string GuestU16OrEmpty(lpu16string_t str) {
  return str ? str.value() : std::u16string();
}

dword_result_t XamBuildResourceLocator_entry(qword_t module,
                                             lpu16string_t container,
                                             lpu16string_t resource,
                                             lpvoid_t buffer_ptr,
                                             dword_t buffer_count) {
  return keXamBuildResourceLocator(module, GuestU16OrEmpty(container),
                                   GuestU16OrEmpty(resource), buffer_ptr,
                                   buffer_count);
}
DECLARE_XAM_EXPORT1(XamBuildResourceLocator, kNone, kImplemented);

dword_result_t XamBuildGamercardResourceLocator_entry(lpu16string_t filename,
                                                      lpvoid_t buffer_ptr,
                                                      dword_t buffer_count) {
  // On an actual xbox these funcs would return a locator to xam.xex resources,
  // but for Xenia we can return a locator to the resources as local files. (big
  // thanks to MS for letting XamBuildResourceLocator return local file
  // locators!)

  // If you're running an app that'll need them, make sure to extract xam.xex
  // resources with xextool ("xextool -d . xam.xex") and add a .xzp extension.
  const auto xam_module = kernel_state()->GetModule("xam", true);

  return keXamBuildResourceLocator(xam_module ? xam_module->hmodule_ptr() : 0,
                                   u"gamercrd", GuestU16OrEmpty(filename), buffer_ptr,
                                   buffer_count);
}
DECLARE_XAM_EXPORT1(XamBuildGamercardResourceLocator, kNone, kImplemented);

dword_result_t XamBuildSharedSystemResourceLocator_entry(lpu16string_t filename,
                                                         lpvoid_t buffer_ptr,
                                                         dword_t buffer_count) {
  const auto xam_module = kernel_state()->GetModule("xam", true);

  // see notes inside XamBuildGamercardResourceLocator above
  return keXamBuildResourceLocator(xam_module ? xam_module->hmodule_ptr() : 0,
                                   u"shrdres", GuestU16OrEmpty(filename), buffer_ptr,
                                   buffer_count);
}
DECLARE_XAM_EXPORT1(XamBuildSharedSystemResourceLocator, kNone, kImplemented);

dword_result_t XamBuildLegacySystemResourceLocator_entry(lpu16string_t filename,
                                                         lpvoid_t buffer_ptr,
                                                         dword_t buffer_count) {
  return XamBuildSharedSystemResourceLocator_entry(filename, buffer_ptr,
                                                   buffer_count);
}
DECLARE_XAM_EXPORT1(XamBuildLegacySystemResourceLocator, kNone, kImplemented);

dword_result_t XamBuildXamResourceLocator_entry(lpu16string_t filename,
                                                lpvoid_t buffer_ptr,
                                                dword_t buffer_count) {
  return keXamBuildResourceLocator(0, u"xam", filename.value(), buffer_ptr,
                                   buffer_count);
}
DECLARE_XAM_EXPORT1(XamBuildXamResourceLocator, kNone, kImplemented);

dword_result_t XamGetCachedTitleName_entry(dword_t title_id,
                                           dword_t title_name_address,
                                           lpdword_t title_name_length_ptr) {
  char16_t* title_name_ptr =
      kernel_state()->memory()->TranslateVirtual<char16_t*>(title_name_address);

  if (!title_id) {
    *title_name_ptr = 0;
    *title_name_length_ptr = 1;

    return X_ERROR_INVALID_PARAMETER;
  }

  // xam 17559 (0x816A3A80) answers ERROR_IO_PENDING (997) for a title not
  // in its cache yet; only the running title's name is known here.
  if (title_id != kernel_state()->title_id()) {
    if (title_name_ptr) {
      *title_name_ptr = 0;
    }
    if (title_name_length_ptr) {
      *title_name_length_ptr = 0;
    }
    return X_ERROR_IO_PENDING;
  }

  std::u16string title_name = xe::to_utf16(
      kernel_state()->emulator()->game_info_database()->GetTitleName());

  // At most min(*length, 23) characters with the terminator (0x816A35DC).
  const uint32_t limit =
      std::min<uint32_t>(title_name_length_ptr ? uint32_t(*title_name_length_ptr) : 0u,
                         23);
  const size_t copied = xe::string_util::copy_and_swap_truncating(
      title_name_ptr, title_name, limit);
  if (title_name_length_ptr) {
    *title_name_length_ptr = limit ? uint32_t(copied + 1) : 0;
  }

  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamGetCachedTitleName, kNone, kImplemented);

dword_result_t XamReadString_entry(dword_t title_id, qword_t id,
                                   dword_t user_index, dword_t string_out_ptr,
                                   lpdword_t string_size_ptr,
                                   pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  if (!string_out_ptr || id == 0xFFFF) {
    return X_E_INVALIDARG;
  }

  if (!string_size_ptr) {
    return X_E_INSUFFICIENT_BUFFER;
  }

  auto run = [=](uint32_t& extended_error, uint32_t& length) -> X_RESULT {
    X_STATUS result = X_ERROR_SUCCESS;

    // 584111F7 reads leaderboard strings
    const std::u16string localized_string = xe::to_utf16(
        kernel_state()->emulator()->game_info_database()->GetLocalizedString(
            static_cast<uint32_t>(id)));

    const size_t str_buffer_size = *string_size_ptr;

    char16_t* str_buffer =
        kernel_memory()->TranslateVirtual<char16_t*>(string_out_ptr);

    xe::string_util::copy_and_swap_truncating(str_buffer, localized_string,
                                              str_buffer_size);

    extended_error = X_HRESULT_FROM_WIN32(result);
    length = 0;

    return result;
  };

  if (!overlapped_ptr) {
    uint32_t extended_error, length = 0;
    return run(extended_error, length);
  }

  kernel_state()->CompleteOverlappedDeferredEx(run, overlapped_ptr);
  return X_ERROR_IO_PENDING;
}
DECLARE_XAM_EXPORT1(XamReadString, kNone, kImplemented);

// A kernel version packed as 4.4.16.8 bits.
static uint32_t PackSystemVersion(const KernelVersion& version) {
  return uint32_t(version.major) << 28 | (uint32_t(version.minor) & 0xF) << 24 |
         uint32_t(version.build) << 8 | (uint32_t(version.qfe) & 0xFF);
}

dword_result_t XamGetSystemVersion_entry() {
  return PackSystemVersion(*kernel_state()->GetKernelVersion());
}
DECLARE_XAM_EXPORT1(XamGetSystemVersion, kNone, kImplemented);

void XCustomRegisterDynamicActions_entry() {
  // ???
}
DECLARE_XAM_EXPORT1(XCustomRegisterDynamicActions, kNone, kStub);

// xam 17559, 0x816FB0F0: um desvio para o import 0x81A731A4, que é o export
// 0x22 do kernel, HalGetCurrentAVPack (devolve o mesmo valor).
dword_result_t XGetAVPack_entry() {
  // Value from
  // https://github.com/Free60Project/libxenon/blob/920146f/libxenon/drivers/xenos/xenos_videomodes.h
  // DWORD
  // Not sure what the values are for this, but 6 is VGA.
  // Other likely values are 3/4/8 for HDMI or something.
  // Games seem to use this as a PAL check - if the result is not 3/4/6/8
  // they explode with errors if not in PAL mode.
  return (cvars::avpack);
}
DECLARE_XAM_EXPORT1(XGetAVPack, kNone, kImplemented);

dword_result_t XamGetCurrentTitleId_entry() {
  return kernel_state()->emulator()->title_id();
}
DECLARE_XAM_EXPORT1(XamGetCurrentTitleId, kNone, kImplemented);

dword_result_t XamIsCurrentTitleDash_entry(const ppc_context_t& ctx) {
  return ctx->kernel_state->title_id() == kDashboardID;
}
DECLARE_XAM_EXPORT1(XamIsCurrentTitleDash, kNone, kImplemented);

dword_result_t XamSetDashContext_entry(dword_t value,
                                       const ppc_context_t& ctx) {
  // checks XexCheckExecutablePrivilege(8) but we don't care
  if (value != ctx->kernel_state->dash_context_) {
    ctx->kernel_state->dash_context_ = value;
    kernel_state()->BroadcastNotification(
        kXNotificationSystemDashContextChanged, 0);
  }
  return 0;
}
DECLARE_XAM_EXPORT1(XamSetDashContext, kNone, kImplemented);

dword_result_t XamGetDashContext_entry(const ppc_context_t& ctx) {
  return ctx->kernel_state->dash_context_;
}
DECLARE_XAM_EXPORT1(XamGetDashContext, kNone, kImplemented);

dword_result_t XamGetExecutionId_entry(lpdword_t info_ptr) {
  auto module = kernel_state()->GetExecutableModule();
  assert_not_null(module);

  uint32_t guest_hdr_ptr;
  X_STATUS result =
      module->GetOptHeader(XEX_HEADER_EXECUTION_INFO, &guest_hdr_ptr);

  if (XFAILED(result)) {
    return result;
  }

  *info_ptr = guest_hdr_ptr;
  return X_STATUS_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamGetExecutionId, kNone, kImplemented);

void XamLoaderRegisterLaunchRequestCallback_entry(dword_t callback) {
  auto xam = kernel_state()->GetKernelModule<XamModule>("xam.xex");
  if (xam) {
    xam->SetLaunchCallback(callback);
  }
}
DECLARE_XAM_EXPORT1(XamLoaderRegisterLaunchRequestCallback, kNone, kStub);

static std::string HexBytes(const std::vector<uint8_t>& data,
                            size_t max_bytes) {
  const size_t shown = std::min(data.size(), max_bytes);
  std::string hex;
  hex.reserve(shown * 2 + 3);
  for (size_t i = 0; i < shown; ++i) {
    hex += fmt::format("{:02X}", data[i]);
  }
  if (shown < data.size()) {
    hex += "...";
  }
  return hex;
}

static constexpr size_t kLaunchDataLogBytes = 64;

dword_result_t XamLoaderSetLaunchData_entry(lpvoid_t data, dword_t size) {
  auto xam = kernel_state()->GetKernelModule<XamModule>("xam.xex");
  auto& loader_data = xam->loader_data();
  const uint32_t copy_size = std::min(size.value(), MAX_LAUNCH_DATA_SIZE);
  loader_data.launch_data_present = size ? true : false;
  loader_data.launch_data.resize(copy_size);
  std::memcpy(loader_data.launch_data.data(), data, copy_size);
  XELOGI("XamLoaderSetLaunchData: size={} data={}", uint32_t(size),
         HexBytes(loader_data.launch_data, kLaunchDataLogBytes));
  return 0;
}
DECLARE_XAM_EXPORT1(XamLoaderSetLaunchData, kNone, kSketchy);

// Stands in for the dashboard, which names the game in launch data.
static void ChooseIndieGameLaunchData(XamModule::LoaderData& loader_data) {
  std::string file_name;
  uint32_t device_id = 0;
  std::string display_name;
  if (!xeXamChooseIndieGame(&file_name, &device_id, &display_name)) {
    return;
  }
  auto& data = loader_data.launch_data;
  data.assign(0x34, 0);
  xe::store_and_swap<uint32_t>(data.data(), 0xCAFEBABE);
  std::memcpy(data.data() + 4, file_name.data(),
              std::min<size_t>(file_name.size(), 0x2A));
  xe::store_and_swap<uint32_t>(data.data() + 0x30, device_id);
  loader_data.launch_data_present = true;
  kernel_state()->emulator()->SetTitleName(display_name);
}

dword_result_t XamLoaderGetLaunchDataSize_entry(lpdword_t size_ptr) {
  if (!size_ptr) {
    return X_ERROR_INVALID_PARAMETER;
  }

  auto xam = kernel_state()->GetKernelModule<XamModule>("xam.xex");
  auto& loader_data = xam->loader_data();
  if (loader_data.launch_data.empty() && !loader_data.launch_data_read &&
      kernel_state()->title_id() == kXN_2002) {
    ChooseIndieGameLaunchData(loader_data);
  }
  if (loader_data.launch_data.empty()) {
    *size_ptr = 0;
    XELOGI("XamLoaderGetLaunchDataSize: none");
    return X_ERROR_NOT_FOUND;
  }

  const uint32_t size = uint32_t(loader_data.launch_data.size());
  *size_ptr = size;
  XELOGI("XamLoaderGetLaunchDataSize: size={} data={}", size,
         HexBytes(loader_data.launch_data, kLaunchDataLogBytes));
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamLoaderGetLaunchDataSize, kNone, kSketchy);

dword_result_t XamLoaderGetLaunchData_entry(lpvoid_t buffer_ptr,
                                            dword_t buffer_size) {
  auto xam = kernel_state()->GetKernelModule<XamModule>("xam.xex");
  auto& loader_data = xam->loader_data();
  if (!loader_data.launch_data_present || loader_data.launch_data.empty()) {
    XELOGI("XamLoaderGetLaunchData: none");
    return X_ERROR_NOT_FOUND;
  }

  // xam 17559 (0x81699A78): a buffer smaller than the data copies nothing and
  // gives ERROR_BUFFER_OVERFLOW; a read that fits consumes the data, so the
  // next one finds none.
  const uint32_t size = uint32_t(loader_data.launch_data.size());
  if (size > buffer_size) {
    XELOGI("XamLoaderGetLaunchData: buffer_size={} < size={}",
           uint32_t(buffer_size), size);
    return X_ERROR_BUFFER_OVERFLOW;
  }
  std::memcpy(buffer_ptr, loader_data.launch_data.data(), size);
  XELOGI("XamLoaderGetLaunchData: buffer_size={} copied={} data={}",
         uint32_t(buffer_size), size,
         HexBytes(loader_data.launch_data, kLaunchDataLogBytes));
  loader_data.launch_data.clear();
  loader_data.launch_data_present = false;
  loader_data.launch_data_read = true;
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamLoaderGetLaunchData, kNone, kSketchy);

// Guest paths are case-insensitive so a title's spelling of a name may not
// match the file on disk. Look the real one up in the directory.
static std::filesystem::path ResolveHostFileName(
    const std::filesystem::path& path) {
  const auto dir = path.parent_path();
  const std::string name = xe::path_to_utf8(path.filename());
  if (dir.empty() || name.empty()) {
    return path;
  }
  for (const auto& info : xe::filesystem::ListFiles(dir)) {
    if (xe::utf8::equal_case(xe::path_to_utf8(info.name), name)) {
      return dir / info.name;
    }
  }
  return path;
}

// Whether |path| names a device rather than a file next to the title.
static bool NamesDevice(std::string_view path) {
  return path.find(':') != std::string_view::npos || path.starts_with('\\');
}

// The console's XamLoaderLaunchTitleEx, which XamLoaderLaunchTitle calls with
// flag 4. The D: drive path is only checked for flag 4.
static void LaunchTitle(std::string path, std::string_view d_drive_path,
                        uint32_t flags) {
  // Unowned, this frame never unwinds.
  auto* xam = kernel_state()->GetKernelModule<XamModule>("xam.xex").get();

  auto& loader_data = xam->loader_data();
  loader_data.launch_flags = flags;

  // Flag 4 exits to the dashboard for a path rooted at a device. Flag 2 boots
  // the disc in the tray in place of the path, and with no tray to emulate
  // that exits to the dashboard too.
  if ((flags & 2) || ((flags & 4) && (path.starts_with('\\') ||
                                      d_drive_path.starts_with('\\')))) {
    path.clear();
  }
  // A path on a device that doesn't resolve can't be launched, like the
  // X:\xbox.xex XeFu exits to.
  const vfs::Entry* entry = nullptr;
  if (NamesDevice(path)) {
    entry = kernel_state()->file_system()->ResolvePath(path);
    if (!entry) {
      XELOGW("XamLoaderLaunchTitle: {} does not exist, exiting to dashboard",
             path);
      // xbox.xex starts the XeFu build it picked for the game from XeFu's
      // folder. XeFu exits to xbox.xex, which a folder can do without.
      auto emulator = kernel_state()->emulator();
      const std::string name = xe::utf8::find_name_from_guest_path(path);
      if (emulator->title_id() == kXeFuTitleId &&
          !xe::utf8::equal_case(name, "xbox.xex")) {
        emulator->ReportMissingXeFuFile(name);
      }
      path.clear();
    }
  }

  // An empty path means exit to dashboard.
  if (!path.empty()) {
    loader_data.launch_data_present = true;

    std::filesystem::path host_path = loader_data.host_path;
    std::string launch_path = xe::path_to_utf8(path);

    XELOGI("XamLoaderLaunchTitle: original host_path={}, launch_path={}",
           xe::strip_pii(loader_data.host_path), launch_path);

    // Remove common guest path prefixes (case-insensitive since Xbox
    // paths are case-insensitive, games may pass e.g. "GAME:\")
    auto remove_prefix = [&launch_path](std::string_view prefix) {
      if (xe::utf8::starts_with_case(launch_path, prefix)) {
        launch_path = launch_path.substr(prefix.length());
      }
    };
    remove_prefix("game:\\");
    remove_prefix("d:\\");

    if (NamesDevice(launch_path)) {
      // Any other device is outside the title. Only a file a host directory
      // backs can be launched from there.
      auto host_entry = dynamic_cast<const vfs::HostPathEntry*>(entry);
      if (!host_entry ||
          (host_entry->attributes() & vfs::kFileAttributeDirectory)) {
        XELOGW("XamLoaderLaunchTitle: can't launch {}, exiting to dashboard",
               path);
        kernel_state()->ExitToDashboard();
        return;
      }
      host_path = host_entry->host_path();
      launch_path = "";
    } else if (host_path.extension() == ".xex") {
      host_path.remove_filename();
      host_path = ResolveHostFileName(host_path / launch_path);
      launch_path = "";
    }

    XELOGI("XamLoaderLaunchTitle: normalized host_path={}, launch_path={}",
           xe::strip_pii(xe::path_to_utf8(host_path)), launch_path);

    // Handle title launch in-process via full Shutdown/Setup cycle. Disabled
    // on macOS — pthread_cancel there doesn't run C++ destructors, so
    // force-terminated guest threads leak locks and deadlock teardown; spawn a
    // fresh process instead.
#if !XE_PLATFORM_MAC
    if (cvars::in_process_title_relaunch) {
      auto emulator = kernel_state()->emulator();

      XELOGI("XamLoaderLaunchTitle: in-process relaunch to '{}'",
             xe::strip_pii(xe::path_to_utf8(host_path)));

      auto new_host_path = xe::path_to_utf8(host_path);
      auto new_launch_module = launch_path;
      auto new_flags = loader_data.launch_flags;
      auto new_data = loader_data.launch_data;
      auto current_thread = XThread::GetCurrentThread();

      // Must dispatch from a non-guest thread — RelaunchTitle terminates
      // all guest threads including the caller.
      std::thread([emulator, new_host_path = std::move(new_host_path),
                   new_launch_module = std::move(new_launch_module), new_flags,
                   new_data = std::move(new_data)]() mutable {
        emulator->RelaunchTitle(new_host_path, new_launch_module, new_flags,
                                std::move(new_data));
      }).detach();

      // Stop running guest code; RelaunchTitle terminates us. Suspend can
      // return on POSIX, so park rather than fall through to spawn.
      current_thread->Suspend(nullptr);
      while (true) {
        xe::threading::NanoSleep(int64_t(1'000'000'000));
      }
    }
#endif  // !XE_PLATFORM_MAC

    const std::string launch_data_hex =
        HexBytes(loader_data.launch_data, loader_data.launch_data.size());

    auto on_launch_new_title =
        kernel_state()->emulator()->on_launch_new_title();
    if (on_launch_new_title) {
      XELOGI("XamLoaderLaunchTitle: spawning new title process");
      // The new process has no drive of its own to find the game in.
      auto* emulator = kernel_state()->emulator();
      on_launch_new_title(xe::path_to_utf8(host_path), launch_path,
                          loader_data.launch_flags, launch_data_hex,
                          emulator->KeepsXboxGame(host_path)
                              ? xe::path_to_utf8(emulator->xbox_disc_path())
                              : std::string());
    }

    XELOGI("XamLoaderLaunchTitle: terminating to launch new title");
    kernel_state()->TerminateTitle();  // Does not return.
  }

  XELOGI("XamLoaderLaunchTitle: game requested exit to dashboard");
  kernel_state()->ExitToDashboard();
}

// Where a system image is: the folder of the running system title
// (\\SystemRoot), or the system update folder (system_update_path, else the
// one of avatar_asset_package, <$SystemUpdate>/FFFE07DF00000002), mounted
// for the load. The console looks in its flash and system update cache
// (0x8168CAB8).
static std::string LookupSystemImage(std::string_view name) {
  auto* file_system = kernel_state()->file_system();
  const std::string in_root = fmt::format("\\SystemRoot\\{}", name);
  if (file_system->ResolvePath(in_root)) {
    return in_root;
  }
  const std::filesystem::path folder =
      !cvars::system_update_path.empty()
          ? cvars::system_update_path
          : cvars::avatar_asset_package.parent_path();
  if (folder.empty()) {
    return {};
  }
  if (!std::filesystem::exists(folder / std::filesystem::path(name))) {
    return {};
  }
  // One mount per folder: system_update_path can change while images loaded
  // from the old folder stay open, so that one isn't replaced.
  constexpr std::string_view kMount = "\\Device\\KixeniaSystemUpdate";
  static std::mutex mounts_mutex;
  static std::vector<std::filesystem::path> mounted_folders;
  std::lock_guard<std::mutex> lock(mounts_mutex);
  for (size_t i = 0;; ++i) {
    const std::string mount =
        i ? fmt::format("{}{}", kMount, i) : std::string(kMount);
    if (mounted_folders.size() <= i) {
      mounted_folders.resize(i + 1);
    }
    const bool mounted = file_system->GetDevice(mount) != nullptr;
    if (mounted && mounted_folders[i] != folder) {
      continue;
    }
    const std::string in_update = fmt::format("{}\\{}", mount, name);
    if (!mounted) {
      auto device = std::make_unique<vfs::HostPathDevice>(mount, folder, true);
      if (!device->Initialize() ||
          !file_system->RegisterDevice(std::move(device))) {
        return {};
      }
      mounted_folders[i] = folder;
    }
    return file_system->ResolvePath(in_update) ? in_update : std::string();
  }
}

// Without the image, asks the user (once a run, through the UI) to install
// the system update, as the console has it in its update cache, and blocks
// this guest thread until they're done.
static bool RequestSystemUpdate(std::string_view name) {
  auto request = kernel_state()->emulator()->on_system_update_request();
  if (!request) {
    return false;
  }
  // Shared with the callback, which may outlive this wait if the title ends.
  struct Answer {
    xe::threading::Fence fence;
    std::atomic<bool> installed{false};
  };
  auto answer = std::make_shared<Answer>();
  if (!request(std::string(name), [answer](bool installed) {
        answer->installed = installed;
        answer->fence.Signal();
      })) {
    return false;
  }
  XELOGI("Waiting for the user to install the system update for {}", name);
  kernel_state()->BroadcastNotification(kXNotificationSystemUI, true);
  GuestScheduler::WaitOnFence(answer->fence);
  kernel_state()->BroadcastNotification(kXNotificationSystemUI, false);
  return answer->installed;
}

static std::string FindSystemImage(std::string_view name) {
  std::string path = LookupSystemImage(name);
  if (path.empty() && RequestSystemUpdate(name)) {
    path = LookupSystemImage(name);
  }
  return path;
}

uint32_t xeXdfLaunchNewImageFromCache(std::string_view name,
                                      const uint8_t* data, uint32_t size,
                                      uint32_t flags) {
  // 0x817F5A14: no name, or data with no size.
  if (name.empty() || (data && !size)) {
    return X_E_INVALIDARG;
  }
  const std::string path = FindSystemImage(name);
  if (path.empty()) {
    XELOGW("XdfLaunchNewImageFromCache: {} not found", name);
    return X_E_NOTFOUND;  // 0x817F56F4
  }
  // XamLoaderSetLaunchData, then XamLoaderLaunchTitleEx(path, 0, 0, flags)
  // (0x817F5738-0x817F5758; the flags are the export's 4th argument,
  // 0x817F5A10).
  auto xam = kernel_state()->GetKernelModule<XamModule>("xam.xex");
  auto& loader_data = xam->loader_data();
  const uint32_t copy_size = data ? std::min(size, MAX_LAUNCH_DATA_SIZE) : 0;
  loader_data.launch_data_present = copy_size != 0;
  loader_data.launch_data.assign(data, data + copy_size);
  XELOGI("XdfLaunchNewImageFromCache: {} with {} bytes of launch data", path,
         copy_size);
  LaunchTitle(path, {}, flags);
  return X_E_SUCCESS;
}

dword_result_t XdfLaunchNewImageFromCache_entry(lpstring_t name_ptr,
                                                lpvoid_t data_ptr,
                                                dword_t size,
                                                dword_t flags) {
  if (!name_ptr) {
    return X_E_INVALIDARG;
  }
  return xeXdfLaunchNewImageFromCache(
      name_ptr.value(), data_ptr ? data_ptr.as<const uint8_t*>() : nullptr,
      size, flags);
}
DECLARE_XAM_EXPORT1(XdfLaunchNewImageFromCache, kNone, kSketchy);

void XamLoaderLaunchTitle_entry(lpstring_t raw_name_ptr, dword_t flags) {
  LaunchTitle(raw_name_ptr ? raw_name_ptr.value() : std::string(), {},
              flags | 4);
}
DECLARE_XAM_EXPORT1(XamLoaderLaunchTitle, kNone, kSketchy);

// Nothing mounts the D: drive path, and the command line isn't passed on.
void XamLoaderLaunchTitleEx_entry(lpstring_t raw_name_ptr,
                                  lpstring_t raw_d_drive_path_ptr,
                                  lpstring_t raw_command_line_ptr,
                                  dword_t flags) {
  const std::string d_drive_path =
      raw_d_drive_path_ptr ? raw_d_drive_path_ptr.value() : std::string();
  if (!d_drive_path.empty() || raw_command_line_ptr) {
    XELOGW(
        "XamLoaderLaunchTitleEx: not mounting D: drive path {} or passing "
        "command line {}",
        d_drive_path,
        raw_command_line_ptr ? raw_command_line_ptr.value() : std::string());
  }
  LaunchTitle(raw_name_ptr ? raw_name_ptr.value() : std::string(), d_drive_path,
              flags);
}
DECLARE_XAM_EXPORT1(XamLoaderLaunchTitleEx, kNone, kSketchy);

void XamLoaderTerminateTitle_entry() { kernel_state()->ExitToDashboard(); }
DECLARE_XAM_EXPORT1(XamLoaderTerminateTitle, kNone, kSketchy);

// Navigates to the URI pushed with XamPushBackURI, or with none reboots to the
// dashboard.
void XamNavigateBack_entry() { kernel_state()->ExitToDashboard(); }
DECLARE_XAM_EXPORT1(XamNavigateBack, kNone, kSketchy);

uint32_t XamAllocImpl(uint32_t flags, uint32_t size,
                      xe::be<uint32_t>* out_ptr) {
  // xam 17559 heap path (0x816E63F0, 0x816E5D58): no place for the pointer
  // is E_INVALIDARG, an allocation that fails is E_OUTOFMEMORY.
  if (!out_ptr) {
    return X_E_INVALIDARG;
  }
  if (flags & 0x00100000) {  // HEAP_ZERO_memory used unless this flag
    // do nothing!
    // maybe we ought to fill it with nonzero garbage, but otherwise this is a
    // flag we can safely ignore
  }

  // Allocate from the heap. Not sure why XAM does this specially, perhaps
  // it keeps stuff in a separate heap?
  // chrispy: there is a set of different heaps it uses, an array of them. the
  // top 4 bits of the 32 bit flags seems to select the heap
  uint32_t ptr = kernel_state()->memory()->SystemHeapAlloc(size);
  *out_ptr = ptr;

  return ptr ? X_ERROR_SUCCESS : 0x8007000E;  // E_OUTOFMEMORY
}

dword_result_t XamAlloc_entry(dword_t flags, dword_t size, lpdword_t out_ptr) {
  return XamAllocImpl(flags, size, out_ptr);
}
DECLARE_XAM_EXPORT1(XamAlloc, kMemory, kImplemented);

// xam 17559's table at 0x815FBA64: {0x20000404, 0x204, 0x04, 0x404}.
static const uint32_t XamPhysicalProtTable[4] = {
    X_MEM_LARGE_PAGES | X_PAGE_WRITECOMBINE | X_PAGE_READWRITE,
    X_PAGE_READWRITE | X_PAGE_NOCACHE, X_PAGE_READWRITE,
    X_PAGE_WRITECOMBINE | X_PAGE_READWRITE};

dword_result_t XamAllocEx_entry(dword_t phys_flags, dword_t flags, dword_t size,
                                lpdword_t out_ptr, const ppc_context_t& ctx) {
  if ((flags & 0x40000000) == 0) {
    return XamAllocImpl(flags, size, out_ptr);
  }

  uint32_t flags_remapped = phys_flags;
  if ((phys_flags & 0xF000000) == 0) {
    // setting default alignment
    flags_remapped = 0xC000000 | phys_flags & 0xF0FFFFFF;
  }

  uint32_t result = xboxkrnl::xeMmAllocatePhysicalMemoryEx(
      2, size, XamPhysicalProtTable[(flags_remapped >> 28) & 0b11], 0,
      0xFFFFFFFF, 1 << ((flags_remapped >> 24) & 0xF));

  if (result && (flags_remapped & 0x40000000) != 0) {
    memset(ctx->TranslateVirtual<uint8_t*>(result), 0, size);
  }

  *out_ptr = result;
  return result ? 0 : 0x8007000E;
}
DECLARE_XAM_EXPORT1(XamAllocEx, kMemory, kImplemented);

dword_result_t XamFree_entry(lpdword_t ptr) {
  kernel_state()->memory()->SystemHeapFree(ptr.guest_address());

  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamFree, kMemory, kImplemented);

// http://www.noxa.org/blog/2011/02/28/building-an-xbox-360-emulator-part-3-feasibilityos/
// http://www.noxa.org/blog/2011/08/13/building-an-xbox-360-emulator-part-5-xex-files/
dword_result_t RtlSleep_entry(dword_t dwMilliseconds, dword_t bAlertable) {
  uint64_t delay{};

  // INFINITE is the relative 0x8000000000000000 (0x81721BC0), anything else
  // is relative in 100-nanosecond intervals.
  delay = dwMilliseconds == -1
              ? uint64_t{0x8000000000000000}
              : static_cast<uint64_t>(util::MillisecondsToWaitTicks(dwMilliseconds));

  X_STATUS result = xboxkrnl::KeDelayExecutionThread(MODE::UserMode, bAlertable,
                                                     &delay, nullptr);

  // If the delay was interrupted by an APC, keep delaying the thread
  while (bAlertable && result == X_STATUS_ALERTED) {
    result = xboxkrnl::KeDelayExecutionThread(MODE::UserMode, bAlertable,
                                              &delay, nullptr);
  }

  return result == X_STATUS_SUCCESS ? X_STATUS_SUCCESS : X_STATUS_USER_APC;
}
DECLARE_XAM_EXPORT1(RtlSleep, kNone, kImplemented);

dword_result_t SleepEx_entry(dword_t dwMilliseconds, dword_t bAlertable) {
  return RtlSleep_entry(dwMilliseconds, bAlertable);
}
DECLARE_XAM_EXPORT1(SleepEx, kNone, kImplemented);

// https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-sleep
void Sleep_entry(dword_t dwMilliseconds) {
  RtlSleep_entry(dwMilliseconds, false);
}
DECLARE_XAM_EXPORT1(Sleep, kNone, kImplemented);

// https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-gettickcount
dword_result_t GetTickCount_entry() { return Clock::QueryGuestUptimeMillis(); }
DECLARE_XAM_EXPORT1(GetTickCount, kNone, kImplemented);

dword_result_t RtlSetLastNTError_entry(dword_t error_code) {
  const uint32_t result =
      xe::kernel::xboxkrnl::xeRtlNtStatusToDosError(error_code);
  XThread::SetLastError(result);

  return result;
}
DECLARE_XAM_EXPORT1(RtlSetLastNTError, kNone, kImplemented);

dword_result_t RtlGetLastError_entry() { return XThread::GetLastError(); }
DECLARE_XAM_EXPORT1(RtlGetLastError, kNone, kImplemented);

dword_result_t XGetOverlappedExtendedError_entry(
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  if (!overlapped_ptr) {
    return XThread::GetLastError();
  }
  if (overlapped_ptr->result == X_ERROR_IO_PENDING) {
    return X_ERROR_IO_INCOMPLETE;
  }
  return static_cast<uint32_t>(overlapped_ptr->extended_error);
}
DECLARE_XAM_EXPORT1(XGetOverlappedExtendedError, kNone, kImplemented);

dword_result_t GetLastError_entry() { return RtlGetLastError_entry(); }
DECLARE_XAM_EXPORT1(GetLastError, kNone, kImplemented);

dword_result_t GetModuleHandleA_entry(lpstring_t module_name) {
  xe::be<uint32_t> module_ptr = 0;
  // NULL names the title's module (xam 0x8171C928 passes it on as is).
  const X_STATUS error_code = xe::kernel::xboxkrnl::XexGetModuleHandle(
      module_name ? module_name.value() : "", &module_ptr);

  if (XFAILED(error_code)) {
    RtlSetLastNTError_entry(error_code);

    return NULL;
  }

  return (uint32_t)module_ptr;
}
DECLARE_XAM_EXPORT1(GetModuleHandleA, kNone, kImplemented);

dword_result_t XapipCreateThread_entry(
    lpdword_t thread_attributes, dword_t stack_size, lpvoid_t start_address,
    lpvoid_t parameter, dword_t creation_flags, dword_t thread_processor,
    lpdword_t thread_id) {
  uint32_t flags = (creation_flags >> 2) & 1;

  if (thread_processor != -1) {
    flags |= 1 << thread_processor << 24;
  }

  xe::be<uint32_t> result = 0;

  // xam 17559 (0x81722DC0) starts the routine through XapiThreadStartup,
  // which exits the thread with the routine's return value. The HLE xam has
  // no such trampoline, so the routine runs as the start address itself and
  // its return becomes the exit code the same way.
  const X_STATUS error_code = xe::kernel::xboxkrnl::ExCreateThread(
      &result, stack_size, thread_id, 0, start_address.guest_address(),
      parameter.guest_address(), flags);

  if (XFAILED(error_code)) {
    RtlSetLastNTError_entry(error_code);

    return NULL;
  }

  return (uint32_t)result;
}
DECLARE_XAM_EXPORT1(XapipCreateThread, kNone, kImplemented);

dword_result_t CreateThread_entry(lpdword_t lpThreadAttributes,
                                  dword_t dwStackSize, lpvoid_t lpStartAddress,
                                  lpvoid_t lpParameter, dword_t dwCreationFlags,
                                  lpdword_t lpThreadId) {
  return XapipCreateThread_entry(lpThreadAttributes, dwStackSize,
                                 lpStartAddress, lpParameter, dwCreationFlags,
                                 -1, lpThreadId);
}
DECLARE_XAM_EXPORT1(CreateThread, kNone, kImplemented);

dword_result_t CloseHandle_entry(dword_t hObject) {
  const X_STATUS error_code = xe::kernel::xboxkrnl::NtClose(hObject);

  if (XFAILED(error_code)) {
    RtlSetLastNTError_entry(error_code);

    return false;
  }

  return true;
}
DECLARE_XAM_EXPORT1(CloseHandle, kNone, kImplemented);

dword_result_t ResumeThread_entry(dword_t hThread) {
  uint32_t suspend_count;
  const X_STATUS error_code =
      xe::kernel::xboxkrnl::NtResumeThread(hThread, &suspend_count);

  if (XFAILED(error_code)) {
    RtlSetLastNTError_entry(error_code);

    return -1;
  }

  return suspend_count;
}
DECLARE_XAM_EXPORT1(ResumeThread, kNone, kImplemented);

void ExitThread_entry(dword_t exit_code) {
  xe::kernel::xboxkrnl::ExTerminateThread(exit_code);
}
DECLARE_XAM_EXPORT1(ExitThread, kNone, kImplemented);

dword_result_t GetCurrentThreadId_entry() {
  return XThread::GetCurrentThread()->GetCurrentThreadId();
}
DECLARE_XAM_EXPORT1(GetCurrentThreadId, kNone, kImplemented);

// 0x81722DA0: INFINITE gives no interval (NULL), anything else a relative
// one written to *result, whose guest address comes back.
dword_result_t XapiFormatTimeOut_entry(lpqword_t result,
                                       dword_t dwMilliseconds) {
  if (dwMilliseconds == -1) {
    return 0;
  }
  *result = static_cast<uint64_t>(util::MillisecondsToWaitTicks(dwMilliseconds));
  return result.guest_address();
}
DECLARE_XAM_EXPORT1(XapiFormatTimeOut, kNone, kImplemented);

// 0x81722140: waits again while alertable and alerted; a negative status sets
// the last error and gives -1, any other status (0, 0x80, 0xC0, 0x102) comes
// back as it is.
dword_result_t WaitForSingleObjectEx_entry(dword_t hHandle,
                                           dword_t dwMilliseconds,
                                           dword_t bAlertable) {
  uint64_t timeout =
      static_cast<uint64_t>(util::MillisecondsToWaitTicks(dwMilliseconds));
  uint64_t* timeout_ptr = dwMilliseconds == -1 ? nullptr : &timeout;

  X_STATUS result;
  do {
    result =
        xboxkrnl::NtWaitForSingleObjectEx(hHandle, 1, bAlertable, timeout_ptr);
  } while (bAlertable && result == X_STATUS_ALERTED);

  if (static_cast<int32_t>(result) < 0) {
    RtlSetLastNTError_entry(result);
    return static_cast<uint32_t>(-1);
  }
  return result;
}
DECLARE_XAM_EXPORT1(WaitForSingleObjectEx, kNone, kImplemented);

dword_result_t WaitForSingleObject_entry(dword_t hHandle,
                                         dword_t dwMilliseconds) {
  return WaitForSingleObjectEx_entry(hHandle, dwMilliseconds, 0);
}
DECLARE_XAM_EXPORT1(WaitForSingleObject, kNone, kImplemented);

dword_result_t lstrlenW_entry(lpu16string_t string) {
  // wcslen?
  if (string) {
    return (uint32_t)string.value().length();
  }

  return NULL;
}
DECLARE_XAM_EXPORT1(lstrlenW, kNone, kImplemented);

dword_result_t XGetAudioFlags_entry() {
  if (cvars::avpack == 2) {
    return 2;
  }

  const auto audio_flags = kernel_state()->xconfig()->ReadSetting<uint32_t>(
      XCONFIG_USER_CATEGORY,
      XCONFIG_USER_CATEGORY_ENTRIES::XCONFIG_USER_AUDIO_FLAGS);

  return audio_flags ? audio_flags : 0x10000 | 0x1;
}
DECLARE_XAM_EXPORT1(XGetAudioFlags, kNone, kImplemented);

/*
        todo: this table should instead be pointed to by a member of kernel
   state and initialized along with the process
*/
static int32_t XamRtlRandomTable[128] = {
    1284227242, 1275210071, 573735546,  790525478,  2139871995, 1547161642,
    179605362,  789336058,  688789844,  1801674531, 1563985344, 1957994488,
    1364589140, 1645522239, 287218729,  606747145,  1972579041, 1085031214,
    1425521274, 1482476501, 1844823847, 57989841,   1897051121, 1935655697,
    1078145449, 1960408961, 1682526488, 842925246,  1500820517, 1214440339,
    1647877149, 682003330,  261478967,  2052111302, 162531612,  583907252,
    1336601894, 1715567821, 413027322,  484763869,  1383384898, 1004336348,
    764733703,  854245398,  651377827,  1614895754, 838170752,  1757981266,
    602609370,  1644491937, 926492609,  220523388,  115176313,  725345543,
    261903793,  746137067,  920026266,  1123561945, 1580818891, 1708537768,
    616249376,  1292428093, 562591055,  343818398,  1788223648, 1659004503,
    2077806209, 299502267,  1604221776, 602162358,  630328440,  1606980848,
    1580436667, 1078081533, 492894223,  839522115,  1979792683, 117609710,
    1767777339, 1454471165, 1965331169, 1844237615, 308236825,  329068152,
    412668190,  796845957,  1303643608, 436374069,  1677128483, 527237240,
    813497703,  1060284298, 1770027372, 1177238915, 884357618,  1409082233,
    1958367476, 448539723,  1592454029, 861567501,  963894560,  73586283,
    362288127,  507921405,  113007714,  823518204,  152049171,  1202660629,
    1326574676, 2025429265, 1035525444, 515967899,  1532298954, 2000478354,
    1450960922, 1417001333, 2049760794, 1229272821, 879983540,  1993962763,
    706699826,  776561741,  2111687655, 1343024091, 1637723038, 1220945662,
    484061587,  1390067357};

/*
        Follows xam exactly, the updates to the random table are probably racy.
*/
dword_result_t RtlRandom_entry(lpdword_t seed_out) {
  int32_t table_seed_new = (0x7FFFFFED * *seed_out + 0x7FFFFFC3) % 0x7FFFFFFF;
  *seed_out = table_seed_new;
  uint32_t param_seed_new =
      (0x7FFFFFED * table_seed_new + 0x7FFFFFC3) % 0x7FFFFFFFu;
  *seed_out = param_seed_new;

  int32_t* update_table_position = &XamRtlRandomTable[param_seed_new & 0x7F];

  int32_t result = *update_table_position;
  *update_table_position = table_seed_new;
  return result;
}

DECLARE_XAM_EXPORT1(RtlRandom, kNone, kImplemented);

dword_result_t Refresh_entry() { return X_ERROR_SUCCESS; }
DECLARE_XAM_EXPORT1(Refresh, kNone, kStub);

dword_result_t XamIsSystemExperienceTitleId_entry(dword_t title_id) {
  return IsSystemExperienceTitle(title_id);
}
DECLARE_XAM_EXPORT1(XamIsSystemExperienceTitleId, kNone, kImplemented);

dword_result_t XamIsSystemTitleId_entry(dword_t title_id) {
  return IsSystemTitle(title_id);
}
DECLARE_XAM_EXPORT1(XamIsSystemTitleId, kNone, kImplemented);

dword_result_t XamIsXbox1TitleId_entry(dword_t title_id) {
  return IsOriginalXboxTitle(title_id);
}
DECLARE_XAM_EXPORT1(XamIsXbox1TitleId, kNone, kImplemented);

dword_result_t XamIsChildAccountSignedIn_entry() {
  for (uint32_t i = 0; i < XUserMaxUserCount; i++) {
    const auto& profile = kernel_state()->xam_state()->GetUserProfile(i);
    if (profile && profile->IsParentalControlled()) {
      return true;
    }
  }

  return false;
}
DECLARE_XAM_EXPORT1(XamIsChildAccountSignedIn, kNone, kImplemented);

void XamSetActiveDashAppInfo_entry(pointer_t<X_DASH_APP_INFO> dash_app) {
  if (!dash_app) {
    kernel_state()->xam_state()->dash_app_info_ = {};
    return;
  }
  std::memcpy(&kernel_state()->xam_state()->dash_app_info_, dash_app,
              sizeof(X_DASH_APP_INFO));
}
DECLARE_XAM_EXPORT1(XamSetActiveDashAppInfo, kNone, kImplemented);

void XamGetActiveDashAppInfo_entry(pointer_t<X_DASH_APP_INFO> dash_app) {
  if (!dash_app) {
    return;
  }
  std::memcpy(dash_app, &kernel_state()->xam_state()->dash_app_info_,
              sizeof(X_DASH_APP_INFO));
}
DECLARE_XAM_EXPORT1(XamGetActiveDashAppInfo, kNone, kImplemented);

// The codec DLLs ship in the system update next to dash.xex. xam 17559 loads
// them from its Xdf cache (XdfLoadXexFromCache(name, 8, 0), 0x8168ECD0)
// into the title's process and hands out export 1; here they are found as
// the other system images (FindSystemImage) and loaded as XexLoadImage loads
// a DLL, DllMain included. Without the system update the load fails as on a
// console without the file, 0x80070490 with *out = 0, and Just Dance Disney
// Party then makes no video player.
static uint32_t LoadExtraAVCodecsModule(std::string_view name,
                                        uint32_t* hmodule) {
  const std::string path = FindSystemImage(name);
  if (path.empty()) {
    // Every console has it in its update cache; titles such as Kinect Sesame
    // Street TV don't handle the failure and crash later.
    XELOGW(
        "XamLoadExtraAVCodecs: {} not found; set system_update_path to an "
        "extracted system update ($SystemUpdate)",
        name);
    return X_E_NOTFOUND;
  }
  auto module = kernel_state()->GetModule(path);
  object_ref<UserModule> user_module;
  if (!module) {
    // A failed load gives the NTSTATUS as an HRESULT (| 0x10000000).
    user_module = kernel_state()->LoadUserModule(path);
    if (!user_module) {
      XELOGW("XamLoadExtraAVCodecs: {} did not load", name);
      return X_STATUS_UNSUCCESSFUL | 0x10000000;
    }
    const X_RESULT finished =
        kernel_state()->FinishLoadingUserModule(user_module);
    if (XFAILED(finished)) {
      XELOGW("XamLoadExtraAVCodecs: {} did not finish loading ({:08X})", name,
             finished);
      kernel_state()->UnloadUserModule(user_module);
      return finished | 0x10000000;
    }
    // The last unload releases it, as XexUnloadImage does.
    *hmodule = user_module.release()->hmodule_ptr();
  } else {
    *hmodule = module->hmodule_ptr();
  }
  ++kernel_memory()
        ->TranslateVirtual<X_LDR_DATA_TABLE_ENTRY*>(*hmodule)
        ->load_count;
  XELOGI("XamLoadExtraAVCodecs: {} loaded", name);
  return X_E_SUCCESS;
}

static uint32_t ResolveExtraAVCodecs(uint32_t hmodule, uint32_t* proc) {
  auto module = XModule::GetFromHModule(
      kernel_state(), kernel_memory()->TranslateVirtual(hmodule));
  *proc = module ? module->GetProcAddressByOrdinal(1) : 0;
  return *proc ? X_STATUS_SUCCESS : X_STATUS_PROCEDURE_NOT_FOUND;
}

// XexUnloadImage's rule: the module goes with its last reference.
static void UnloadExtraAVCodecsModule(uint32_t hmodule) {
  auto module = XModule::GetFromHModule(
      kernel_state(), kernel_memory()->TranslateVirtual(hmodule));
  if (!module || module->module_type() == XModule::ModuleType::kKernelModule) {
    return;
  }
  auto ldr_data =
      kernel_memory()->TranslateVirtual<X_LDR_DATA_TABLE_ENTRY*>(hmodule);
  if (--ldr_data->load_count == 0) {
    module->Release();
    kernel_state()->UnloadUserModule(object_ref<UserModule>(
        reinterpret_cast<UserModule*>(module.release())));
  }
}

// The descriptor's critical section, as the console's +12: a guest one, so
// that a thread waiting for another's load (which runs the DLL's DllMain)
// leaves the other fibers running.
static xboxkrnl::X_RTL_CRITICAL_SECTION* ExtraAVCodecsLock(
    util::ExtraAVCodecsState& state) {
  static std::mutex init_mutex;  // runs no guest code
  std::lock_guard<std::mutex> init_lock(init_mutex);
  if (!state.lock) {
    constexpr uint32_t kCriticalSectionBytes = 28;
    state.lock = kernel_memory()->SystemHeapAlloc(kCriticalSectionBytes);
    xboxkrnl::xeRtlInitializeCriticalSection(
        kernel_memory()->TranslateVirtual<xboxkrnl::X_RTL_CRITICAL_SECTION*>(
            state.lock),
        state.lock);
  }
  return kernel_memory()->TranslateVirtual<xboxkrnl::X_RTL_CRITICAL_SECTION*>(
      state.lock);
}

// |out| is the guest's output word, or null.
static uint32_t LoadExtraAVCodecsCommon(util::ExtraAVCodecsState& state,
                                        std::string_view name,
                                        xe::be<uint32_t>* out) {
  auto* lock = ExtraAVCodecsLock(state);
  xboxkrnl::xeRtlEnterCriticalSection(lock);
  uint32_t value = 0;
  uint32_t result = util::LoadExtraAVCodecs(
      state, out ? &value : nullptr,
      [name](uint32_t* hmodule) {
        return LoadExtraAVCodecsModule(name, hmodule);
      },
      ResolveExtraAVCodecs, UnloadExtraAVCodecsModule);
  if (out) {
    *out = value;
  }
  xboxkrnl::xeRtlLeaveCriticalSection(lock);
  return result;
}

static void UnloadExtraAVCodecsCommon(util::ExtraAVCodecsState& state) {
  auto* lock = ExtraAVCodecsLock(state);
  xboxkrnl::xeRtlEnterCriticalSection(lock);
  util::UnloadExtraAVCodecs(state, UnloadExtraAVCodecsModule);
  xboxkrnl::xeRtlLeaveCriticalSection(lock);
}

dword_result_t XamLoadExtraAVCodecs_entry(lpdword_t out) {
  return LoadExtraAVCodecsCommon(
      kernel_state()->xam_state()->extra_av_codecs_, "dash.ExtraAVCodecs.xex",
      out ? reinterpret_cast<xe::be<uint32_t>*>(out.host_address()) : nullptr);
}
DECLARE_XAM_EXPORT1(XamLoadExtraAVCodecs, kNone, kImplemented);

void XamUnloadExtraAVCodecs_entry() {
  UnloadExtraAVCodecsCommon(kernel_state()->xam_state()->extra_av_codecs_);
}
DECLARE_XAM_EXPORT1(XamUnloadExtraAVCodecs, kNone, kImplemented);

dword_result_t XamLoadExtraAVCodecs2_entry(lpdword_t out) {
  return LoadExtraAVCodecsCommon(
      kernel_state()->xam_state()->extra_av_codecs2_,
      "dash.ExtraAVCodecs2.xex", out ? reinterpret_cast<xe::be<uint32_t>*>(out.host_address()) : nullptr);
}
DECLARE_XAM_EXPORT1(XamLoadExtraAVCodecs2, kNone, kImplemented);

void XamUnloadExtraAVCodecs2_entry() {
  UnloadExtraAVCodecsCommon(kernel_state()->xam_state()->extra_av_codecs2_);
}
DECLARE_XAM_EXPORT1(XamUnloadExtraAVCodecs2, kNone, kImplemented);


void XampWebInstrumentationSetProfileCounts_entry(dword_t live_profiles,
                                                  dword_t local_profiles,
                                                  dword_t adult_profiles,
                                                  dword_t child_profiles) {}
DECLARE_XAM_EXPORT1(XampWebInstrumentationSetProfileCounts, kUserProfiles,
                    kStub);

dword_result_t XamDoesOmniNeedConfiguration_entry() { return 0; }
DECLARE_XAM_EXPORT1(XamDoesOmniNeedConfiguration, kNone, kStub);

dword_result_t XamFirstRunExperienceShouldRun_entry() { return 0; }
DECLARE_XAM_EXPORT1(XamFirstRunExperienceShouldRun, kNone, kStub);

dword_result_t QueryPerformanceFrequency_entry(lpqword_t query) {
  uint64_t result = Clock::guest_tick_frequency();
  *query = static_cast<uint32_t>(result);
  return 1;
}
DECLARE_XAM_EXPORT1(QueryPerformanceFrequency, kNone, kImplemented);

void GetSystemTimeAsFileTime_entry(lpqword_t time_ptr,
                                   const ppc_context_t& ctx) {
  if (time_ptr) {
    uint32_t ts_bundle = ctx->kernel_state->GetKeTimestampBundle();
    uint64_t time = Clock::QueryGuestSystemTime();
    ctx->TranslateVirtual<X_TIME_STAMP_BUNDLE*>(ts_bundle)->system_time =
        xe::byte_swap(time);
    *time_ptr = time;
  }
}
DECLARE_XAM_EXPORT1(GetSystemTimeAsFileTime, kNone, kImplemented);

dword_result_t XamIsIptvEnabled_entry() {
  const bool iptv_enabled =
      kernel_state()->xconfig()->ReadSetting<uint32_t>(
          X_CONFIG_CATEGORY::XCONFIG_USER_CATEGORY, XCONFIG_USER_RETAIL_FLAGS) &
      X_RETAIL_FLAGS::IPTVEnabled;

  return !iptv_enabled ? X_E_FAIL : X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamIsIptvEnabled, kNone, kImplemented);

dword_result_t XamIptvGetServiceName_entry(lpdword_t service_name_ptr) {
  auto address = kernel_state()->xam_state()->GetIptvNameAddress();
  auto buffer = kernel_state()->memory()->TranslateVirtual(address);
  char16_t* data_ptr = reinterpret_cast<char16_t*>(buffer);
  kernel_state()->xconfig()->ReadSetting(
      X_CONFIG_CATEGORY::XCONFIG_IPTV_CATEGORY,
      XCONFIG_IPTV_SERVICE_PROVIDER_NAME, data_ptr);
  if (*data_ptr == u'\0') {
    xe::string_util::copy_and_swap_truncating(data_ptr, u"Xenia TV", 9);
  }
  *service_name_ptr = address;

  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamIptvGetServiceName, kNone, kImplemented);

dword_result_t XamGetDvrStorage_entry(lpdword_t dvr_storage,
                                      lpdword_t used_dvr_storage,
                                      lpdword_t hdd_unused_space) {
  *dvr_storage = 0;
  *used_dvr_storage = 0;
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamGetDvrStorage, kNone, kStub);

dword_result_t XamSetDvrStorage_entry(
    dword_t dvr_storage_size, pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamSetDvrStorage, kNone, kStub);

dword_result_t XamLookupCommonStringByIndex_entry(dword_t string_index) {
  return 0;
}
DECLARE_XAM_EXPORT1(XamLookupCommonStringByIndex, kNone, kStub);

dword_result_t XamLogLocalizationEtx_entry(dword_t error_code, dword_t unk) {
  if (error_code == 0x80300034) {
    // uses second unk for some function
    return X_ERROR_SUCCESS;
  } else if (error_code == 0x80300035) {
    // uses second unk for some function
    return X_ERROR_SUCCESS;
  }
  return X_E_NOT_IMPLEMENTED;
}
DECLARE_XAM_EXPORT1(XamLogLocalizationEtx, kNone, kStub);

dword_result_t XamUpdateGetBaseSystemVersion_entry() {
  return PackSystemVersion(KernelVersion(kBaseKernelBuildVersion));
}
DECLARE_XAM_EXPORT1(XamUpdateGetBaseSystemVersion, kNone, kImplemented);

dword_result_t XamUpdateGetCurrentSystemVersion_entry() {
  return PackSystemVersion(*kernel_state()->GetKernelVersion());
}
DECLARE_XAM_EXPORT1(XamUpdateGetCurrentSystemVersion, kNone, kImplemented);

// XamLrc*: the title's side of the companion client link (xlrc.xex is the
// system module behind app 0xF1). Read from xam 17559, where both functions are
// small. There is no companion client here.
//
// XamLrcSetTitlePort (0x81810508) hands the port to the module when it is
// enabled and answers 0 whatever happens. The port is not stored here.
dword_result_t XamLrcSetTitlePort_entry(dword_t port, dword_t unknown) {
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamLrcSetTitlePort, kNone, kSketchy);

// XamLrcVerifyClientId (0x81810558) answers 0 for a client id the module knows
// and 0x525 (no such user) for one it doesn't, or when the module is disabled.
// No client is known here.
dword_result_t XamLrcVerifyClientId_entry(dword_t client_id_ptr,
                                          dword_t unknown) {
  return X_ERROR_NO_SUCH_USER;
}
DECLARE_XAM_EXPORT1(XamLrcVerifyClientId, kNone, kSketchy);

// XamFreeToken (0x819A1B40) does nothing for a null token and frees the token's
// memory otherwise. XamGetToken, which makes one, is not implemented (it
// returns 0), so a token is always null here; the non-null case is not handled.
void XamFreeToken_entry(dword_t token) {}
DECLARE_XAM_EXPORT1(XamFreeToken, kNone, kSketchy);

// Modo do download em segundo plano. XamBackgroundDownloadSetMode (0x8170FF10,
// xam 17559) guarda o valor, sem validar, no objeto em 0x81AC5A48 (sob a trava
// em +0x20) e depois avisa o agendador de downloads; devolve 0.
// XamBackgroundDownloadGetMode (0x81710000) devolve o valor guardado. O valor
// inicial do objeto é 0. O agendador não existe aqui, então só o valor é
// guardado e nenhum download começa.
static std::atomic<uint32_t> g_background_download_mode{0};

dword_result_t XamBackgroundDownloadSetMode_entry(dword_t mode) {
  g_background_download_mode.store(mode, std::memory_order_relaxed);
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamBackgroundDownloadSetMode, kNone, kImplemented);

dword_result_t XamBackgroundDownloadGetMode_entry() {
  return g_background_download_mode.load(std::memory_order_relaxed);
}
DECLARE_XAM_EXPORT1(XamBackgroundDownloadGetMode, kNone, kImplemented);

// XamBackgroundDownloadItemGetHistoryStatus (0x817105B0, xam 17559): converte o
// item (2º argumento, um ponteiro) com o auxiliar 0x81714060, que falha para um
// item nulo; falhando, devolve 1168 (ERROR_NOT_FOUND).
// XamBackgroundDownloadItemGetStatus (0x81710768): no mesmo caso grava 0 nos três
// ponteiros de saída (5º, 6º e 7º argumentos, registros r7 a r9) e devolve 0.
// Itens só nascem de XamBackgroundDownloadItemAdd e GetActiveItem, que não
// existem aqui, então nenhum item válido chega a estas funções: só o caminho do
// item nulo foi provado, o do item real não.
dword_result_t XamBackgroundDownloadItemGetHistoryStatus_entry(
    dword_t unknown, dword_t item, dword_t out) {
  return X_ERROR_NOT_FOUND;
}
DECLARE_XAM_EXPORT1(XamBackgroundDownloadItemGetHistoryStatus, kNone,
                    kSketchy);

dword_result_t XamBackgroundDownloadItemGetStatus_entry(
    dword_t unknown, dword_t item, dword_t arg3, dword_t arg4,
    lpdword_t out1, lpdword_t out2, lpdword_t out3) {
  if (out1) *out1 = 0;
  if (out2) *out2 = 0;
  if (out3) *out3 = 0;
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamBackgroundDownloadItemGetStatus, kNone, kSketchy);

// XamBackgroundDownloadGetActiveItem (0x81710080, xam 17559): chama o método
// 0x81712B84 do gerenciador (o mesmo objeto do GetMode) e devolve sempre 0. Com
// os dois ponteiros (1º e 2º argumentos) não nulos, esse método grava neles o
// identificador do item ativo (campo +1836 do gerenciador) e copia 896 bytes
// dos dados dele (+1848); com algum nulo não faz nada. Não há gerenciador nem
// item ativo aqui (os itens nascem de XamBackgroundDownloadItemAdd, que não
// existe), então grava 0 e 896 bytes zerados; que 0 seja o "sem item" de um
// gerenciador recém-criado não foi lido.
dword_result_t XamBackgroundDownloadGetActiveItem_entry(lpdword_t item_id_out,
                                                        lpvoid_t item_data_out) {
  if (item_id_out && item_data_out) {
    *item_id_out = 0;
    std::memset(item_data_out, 0, 896);
  }
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamBackgroundDownloadGetActiveItem, kNone, kSketchy);

// XCustomGetLastActionPressEx (0x816CCA10, xam 17559). Ninguém grava o último
// toque de ação aqui (o gravador, 0x816CCB20, não foi implementado), então o
// estado fica sempre zerado e o resultado é 232 (ERROR_NO_DATA) com saídas
// zeradas.
static xe::kernel::util::LastActionPress g_last_action_press;

dword_result_t XCustomGetLastActionPressEx_entry(lpdword_t a_ptr,
                                                 lpdword_t b_ptr,
                                                 lpqword_t c_ptr,
                                                 lpvoid_t buffer_ptr,
                                                 lpword_t len_ptr) {
  const bool has_len = len_ptr.guest_address() != 0;
  auto take = xe::kernel::util::TakeLastActionPress(
      g_last_action_press, has_len, has_len ? uint16_t(*len_ptr) : 0);
  if (!take.consumed) {
    if (has_len) *len_ptr = take.len;
    return take.status;
  }
  if (a_ptr) *a_ptr = take.a;
  if (b_ptr) *b_ptr = take.b;
  if (c_ptr) *c_ptr = take.c;
  if (has_len && buffer_ptr) {
    *len_ptr = take.len;
    if (take.len && !take.data.empty()) {
      std::memcpy(buffer_ptr, take.data.data(),
                  std::min<size_t>(take.len, take.data.size()));
    }
  }
  return take.status;
}
DECLARE_XAM_EXPORT1(XCustomGetLastActionPressEx, kNone, kSketchy);

}  // namespace xam
}  // namespace kernel
}  // namespace xe

DECLARE_XAM_EMPTY_REGISTER_EXPORTS(Info);
