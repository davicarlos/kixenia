/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2025 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/xam_avatar.h"

#include <array>
#include <cstring>

#include "xenia/base/cvar.h"
#include "xenia/base/logging.h"
#include "xenia/base/math.h"
#include "xenia/kernel/util/avatar_award.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/user_module.h"
#include "xenia/kernel/util/xex2_info.h"
#include "xenia/kernel/xam/xam_avatar_assets.h"
#include "xenia/kernel/xam/xam_content_device.h"
#include "xenia/kernel/xam/xam_private.h"

// Titles don't expect XamAvatarInitialize to fail: a console always has the
// avatar library. Kinect Sports, for one, keeps going after a failure and
// crashes later, when a player steps in front of the sensor and it builds
// their avatar (0x82559B78 reads the table its initializer 0x82557F50 never
// filled). With the assets, animations and manifests implemented here, saying
// yes is the answer that matches the console.
DEFINE_string(avatar_debug_wear_item, "",
              "Developer option: 32 hex digits, the id of an installed avatar "
              "item (content type 0x9000) to add to the local user's avatar, "
              "to exercise the lookup of installed items. Empty: none.",
              "Avatar");

DEFINE_bool(allow_avatar_initialization, true,
            "Let titles initialize the avatar library (XamAvatarInitialize). "
            "Off, titles that assume it works, like Kinect Sports, can crash.",
            "Kernel");

DECLARE_int32(user_language);

namespace xe {
namespace kernel {
namespace xam {

// Start/End
dword_result_t XamAvatarInitialize_entry(
    dword_t coordinate_system,  // 1, 2, 4, etc
    dword_t unk2,               // 0 or 1
    dword_t processor_number,   // for thread creation?
    lpdword_t function_ptrs,    // 20b, 5 pointers
    lpdword_t unk5,             // data segment ptr
    dword_t unk6                // flags - 0x00300000, 0x30, etc
) {
  // xam 17559 (0x816755E8) has no case for the avatar editor here: it sends
  // the parameters to the avatar app like any title's. The editor passes
  // version 4 and coordinate mode 0, and without them its avatar was built
  // with z the other way round, so it showed the inside of the figure.
  avatar::SetInitializeParameters(coordinate_system, unk2);
  if (kernel_state()->title_id() == kAvatarEditorID) {
    return X_STATUS_SUCCESS;
  }
  return cvars::allow_avatar_initialization ? X_STATUS_SUCCESS : ~0u;
}
DECLARE_XAM_EXPORT1(XamAvatarInitialize, kAvatars, kImplemented);

void XamAvatarShutdown_entry() {
  // In xam 17559 (0x81674940) this is XamUnloadSysApp(0xf2, 1), unloading the
  // avatar app: it was XMsgStartIORequestEx(0xf3, 0x600002, ...) in older ones.
}
DECLARE_XAM_EXPORT1(XamAvatarShutdown, kAvatars, kSketchy);

// Get & Set
dword_result_t XamAvatarGetManifestLocalUser_entry(
    dword_t user_index, pointer_t<X_AVATAR_METADATA> avatar_metadata_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  auto run = [=](uint32_t& extended_error, uint32_t& length) {
    extended_error = X_ERROR_SUCCESS;
    length = 0;

    if (user_index >= XUserMaxUserCount) {
      extended_error = X_E_INVALIDARG;
      return X_ERROR_INVALID_PARAMETER;
    }

    if (!avatar_metadata_ptr) {
      extended_error = X_E_INVALIDARG;
      return X_ERROR_INVALID_PARAMETER;
    }

    const auto user_profile =
        kernel_state()->xam_state()->GetUserProfile(user_index);

    if (!user_profile) {
      extended_error = X_E_NO_SUCH_USER;
      return X_ERROR_FUNCTION_FAILED;
    }

    const uint32_t avatar_info_id =
        static_cast<uint32_t>(UserSettingId::XPROFILE_GAMERCARD_AVATAR_INFO_1);

    X_USER_PROFILE_SETTING avatar_info_setting_data = {};

    avatar_info_setting_data.user_index = static_cast<uint32_t>(user_index);
    avatar_info_setting_data.setting_id = avatar_info_id;
    avatar_info_setting_data.data.type = X_USER_DATA_TYPE::BINARY;
    avatar_info_setting_data.data.data.binary.size = kMaxUserDataSize;
    avatar_info_setting_data.data.data.binary.ptr = 0;

    const uint32_t avatar_metadata_address =
        avatar_metadata_ptr.guest_address();
    // The read moves the address it's given past what it wrote (and past
    // the setting's room when there's nothing to write): a copy, so the
    // fallback below still writes into the title's buffer.
    uint32_t write_address = avatar_metadata_address;
    kernel_state()->xam_state()->user_tracker()->GetUserSetting(
        user_profile->xuid(), kDashboardID, avatar_info_id,
        &avatar_info_setting_data, write_address);

    // Every profile on a console has an avatar, the dashboard makes one. A
    // profile without one gets a random avatar, kept in the profile.
    if (!avatar_info_setting_data.data.data.binary.ptr) {
      uint8_t* manifest =
          kernel_memory()->TranslateVirtual<uint8_t*>(avatar_metadata_address);
      if (!avatar::RandomManifests(manifest, 1, 3)) {
        extended_error = X_E_FAIL;
        return X_ERROR_FUNCTION_FAILED;
      }
      util::avatar_award::StampWearer(manifest, user_profile->xuid());
      kernel_state()->xam_state()->user_tracker()->SetAvatarManifest(
          user_profile->xuid(),
          std::span<const uint8_t>(manifest, avatar::kManifestSize));
    }

    return X_ERROR_SUCCESS;
  };

  if (!overlapped_ptr) {
    uint32_t extended_error, length;
    X_RESULT result = run(extended_error, length);

    return result == X_ERROR_SUCCESS ? result : extended_error;
  }

  kernel_state()->CompleteOverlappedDeferredEx(run, overlapped_ptr);
  return X_ERROR_IO_PENDING;
}
DECLARE_XAM_EXPORT1(XamAvatarGetManifestLocalUser, kAvatars, kSketchy);

// XamAvatarGetManifestsByXuid(user, count, xuids, out_manifests, out_results,
// overlapped), as xam 17559 takes it (0x816749C0; the handler is 0x81982588):
// up to 16 xuids, a manifest of 0x3E8 bytes each into |out_manifests| and a
// result for each into |out_results|, 0 or 0x80990001 (no avatar stored for
// that xuid; the manifest is zeroed then). The names here used to be
// swapped, and neither output was written. Other users' avatars are not kept
// here, so every one has no avatar. The xam first asks
// XexCheckExecutablePrivilege(0x1D) (0x816749E8 calls the kernel export 0x194):
// bit 29 of the executable's system flags, XEX_SYSTEM_ALLOW_AVATAR_GET_METADATA
// _BY_XUID, and without it returns 0x80070005 (access denied) at once, before
// anything is written or the overlapped is touched.
dword_result_t XamAvatarGetManifestsByXuid_entry(
    dword_t user_index, dword_t xuid_count, lpqword_t xuids,
    dword_t out_manifests_ptr, dword_t out_results_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  constexpr uint32_t kMaxXuids = 16;
  constexpr uint32_t kNoAvatar = 0x80990001;
  {
    uint32_t system_flags = 0;
    auto module = kernel_state()->GetExecutableModule();
    if (module) {
      module->GetOptHeader<uint32_t>(XEX_HEADER_SYSTEM_FLAGS, &system_flags);
    }
    if (!(system_flags & XEX_SYSTEM_ALLOW_AVATAR_GET_METADATA_BY_XUID)) {
      return X_E_ACCESS_DENIED;
    }
  }
  const uint32_t count = std::min<uint32_t>(xuid_count, kMaxXuids);
  if (count && out_manifests_ptr &&
      kernel_memory()->IsGuestRangeCommitted(out_manifests_ptr,
                                             count * sizeof(X_AVATAR_METADATA))) {
    std::memset(kernel_memory()->TranslateVirtual(out_manifests_ptr), 0,
                count * sizeof(X_AVATAR_METADATA));
  }
  if (count && out_results_ptr &&
      kernel_memory()->IsGuestRangeCommitted(out_results_ptr, count * 4)) {
    auto* results = kernel_memory()->TranslateVirtual<xe::be<uint32_t>*>(
        out_results_ptr);
    const bool have_manifests =
        out_manifests_ptr && xuids &&
        kernel_memory()->IsGuestRangeCommitted(
            out_manifests_ptr, count * sizeof(X_AVATAR_METADATA));
    for (uint32_t i = 0; i < count; ++i) {
      results[i] = kNoAvatar;
      // A signed-in user's avatar is the one in their profile, as the
      // handler (0x819823C0) reads with XamUserReadProfileSettingsEx;
      // anyone else's is not kept here.
      if (!have_manifests) {
        continue;
      }
      const auto* profile =
          kernel_state()->xam_state()->GetUserProfile(uint64_t(xuids[i]));
      if (!profile) {
        continue;
      }
      const uint32_t avatar_info_id = static_cast<uint32_t>(
          UserSettingId::XPROFILE_GAMERCARD_AVATAR_INFO_1);
      X_USER_PROFILE_SETTING setting = {};
      setting.setting_id = avatar_info_id;
      setting.data.type = X_USER_DATA_TYPE::BINARY;
      setting.data.data.binary.size = kMaxUserDataSize;
      setting.data.data.binary.ptr = 0;
      uint32_t manifest_address =
          out_manifests_ptr + i * uint32_t(sizeof(X_AVATAR_METADATA));
      kernel_state()->xam_state()->user_tracker()->GetUserSetting(
          profile->xuid(), kDashboardID, avatar_info_id, &setting,
          manifest_address);
      if (setting.data.data.binary.ptr) {
        results[i] = X_ERROR_SUCCESS;
      }
    }
  }

  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr,
                                                X_ERROR_SUCCESS);
    return X_ERROR_IO_PENDING;
  }

  return X_STATUS_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamAvatarGetManifestsByXuid, kAvatars, kSketchy)

dword_result_t XamAvatarGetAssetsResultSize_entry(
    dword_t avatar_component_mask, lpdword_t result_buffer_size_ptr,
    lpdword_t gpu_resource_buffer_size_ptr) {
  uint32_t result_size, gpu_resource_size;
  avatar::GetAssetsResultSize(static_cast<uint16_t>(avatar_component_mask),
                              &result_size, &gpu_resource_size);
  if (result_buffer_size_ptr) {
    *result_buffer_size_ptr = result_size;
  }
  if (gpu_resource_buffer_size_ptr) {
    *gpu_resource_buffer_size_ptr = gpu_resource_size;
  }
  return X_STATUS_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamAvatarGetAssetsResultSize, kAvatars, kImplemented);

// Developer option avatar_debug_wear_item: adds an installed item to the
// manifest GetAssets works on, whatever made the manifest.
static void ApplyDebugWearItem(uint8_t* manifest) {
  if (cvars::avatar_debug_wear_item.empty()) {
    return;
  }
  uint8_t id[16] = {};
  const std::string& hex = cvars::avatar_debug_wear_item;
  bool valid = hex.size() == 32;
  for (size_t i = 0; valid && i < 16; ++i) {
    const char pair[3] = {hex[i * 2], hex[i * 2 + 1], 0};
    char* end = nullptr;
    id[i] = static_cast<uint8_t>(std::strtoul(pair, &end, 16));
    valid = end == pair + 2;
  }
  if (!valid || !avatar::AddPartToManifest(manifest, id)) {
    XELOGW("Avatar: avatar_debug_wear_item is not a usable item id");
  }
}

dword_result_t XamAvatarGetAssets_entry(
    pointer_t<X_AVATAR_METADATA> avatar_metadata_ptr,
    dword_t avatar_component_mask, dword_t flags, lpdword_t result_buffer_ptr,
    lpdword_t gpu_resource_buffer_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  // xam works on a copy of the manifest.
  std::array<uint8_t, avatar::kManifestSize> manifest;
  std::memcpy(
      manifest.data(),
      reinterpret_cast<const void*>(avatar_metadata_ptr.host_address()),
      manifest.size());
  ApplyDebugWearItem(manifest.data());
  X_HRESULT result = avatar::GetAssets(
      manifest.data(), static_cast<uint16_t>(avatar_component_mask), flags,
      result_buffer_ptr.guest_address(),
      gpu_resource_buffer_ptr.guest_address());
  // 58410907 doesn't crash if we return failure.
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediateEx(
        overlapped_ptr,
        XSUCCEEDED(result) ? X_ERROR_SUCCESS : X_ERROR_FUNCTION_FAILED,
        result, 0);
    return X_ERROR_IO_PENDING;
  }
  return result;
}
DECLARE_XAM_EXPORT1(XamAvatarGetAssets, kAvatars, kSketchy);

dword_result_t XamAvatarSetCustomAsset_entry(
    dword_t buffer_size, lpdword_t asset_data_ptr, dword_t custom_color_count,
    lpdword_t custom_colors_ptr, dword_t slot_enabled,
    pointer_t<X_AVATAR_METADATA> avatar_metadata_ptr) {
  return avatar::SetCustomAsset(
      buffer_size, asset_data_ptr.guest_address(), custom_color_count,
      custom_colors_ptr.guest_address(), slot_enabled,
      avatar_metadata_ptr.guest_address());
}
DECLARE_XAM_EXPORT1(XamAvatarSetCustomAsset, kAvatars, kSketchy)

dword_result_t XamAvatarSetManifest_entry(
    dword_t user_index, dword_t avatar_info_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  auto run = [=](uint32_t& extended_error, uint32_t& length) {
    extended_error = X_ERROR_SUCCESS;
    length = 0;
    // Update and save settings.
    const auto& user_profile =
        kernel_state()->xam_state()->GetUserProfile(user_index);

    // Skip writing data about users with id != 0 they're not supported
    if (!user_profile) {
      extended_error = X_E_NO_SUCH_USER;
      return X_ERROR_FUNCTION_FAILED;
    }
    if (!avatar_info_ptr) {
      extended_error = X_E_INVALIDARG;
      return X_ERROR_INVALID_PARAMETER;
    }

    const uint32_t avatar_info_id =
        static_cast<uint32_t>(UserSettingId::XPROFILE_GAMERCARD_AVATAR_INFO_1);

    X_USER_PROFILE_SETTING setting_data;
    setting_data.user_index = static_cast<uint32_t>(user_index);
    setting_data.setting_id = avatar_info_id;
    setting_data.data.type = X_USER_DATA_TYPE::BINARY;
    setting_data.data.data.binary.size = kMaxUserDataSize;
    setting_data.data.data.binary.ptr = static_cast<uint32_t>(avatar_info_ptr);

    const UserSetting setting = UserSetting(&setting_data);

    kernel_state()->xam_state()->user_tracker()->UpsertSetting(
        user_profile->xuid(), kDashboardID, &setting);
    // Saved as XamUserWriteProfileSettings saves: whoever shows the avatar
    // hears of it.
    if (user_index < XUserMaxUserCount) {
      const uint32_t user_index_bit = 1u << user_index;
      kernel_state()->BroadcastNotification(
          kXNotificationSystemProfileSettingChanged, user_index_bit);
      kernel_state()->BroadcastNotification(kXNotificationSystemAvatarChanged,
                                            user_index_bit);
    }

    return X_STATUS_SUCCESS;
  };

  if (!overlapped_ptr) {
    uint32_t extended_error, length;
    X_RESULT result = run(extended_error, length);

    return result == X_ERROR_SUCCESS ? result : extended_error;
  }

  kernel_state()->CompleteOverlappedDeferredEx(run, overlapped_ptr);
  return X_ERROR_IO_PENDING;
}
DECLARE_XAM_EXPORT1(XamAvatarSetManifest, kAvatars, kSketchy);

dword_result_t XamAvatarGetMetadataRandom_entry(
    dword_t body_type, dword_t avatars_count,
    pointer_t<X_AVATAR_METADATA> avatar_metadata_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  // 0x8197FF28: body types 1 (male), 2 (female) or 3 (either), up to 100
  // avatars of kManifestSize bytes each.
  X_HRESULT result = X_E_INVALIDARG;
  if (!(body_type & ~3u) && avatars_count && avatars_count <= 100 &&
      avatar_metadata_ptr) {
    result = avatar::RandomManifests(
                 reinterpret_cast<uint8_t*>(avatar_metadata_ptr.host_address()),
                 avatars_count, body_type)
                 ? X_E_SUCCESS
                 : X_E_FAIL;
  }
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediateEx(
        overlapped_ptr,
        XSUCCEEDED(result) ? X_ERROR_SUCCESS : X_ERROR_FUNCTION_FAILED,
        result, 0);
    return X_ERROR_IO_PENDING;
  }
  return result;
}
DECLARE_XAM_EXPORT1(XamAvatarGetMetadataRandom, kAvatars, kImplemented);

// The xam (handler 0x819825A8) counts the profiles that are not signed in and
// have an avatar, into |*profile_count|. There are none kept here: 0, which used
// to be left unwritten, for a title to read whatever was in its variable.
dword_result_t XamAvatarGetMetadataSignedOutProfileCount_entry(
    lpdword_t profile_count_ptr, pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  if (profile_count_ptr) {
    *profile_count_ptr = 0;
  }
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr,
                                                X_ERROR_SUCCESS);
    return X_ERROR_IO_PENDING;
  }

  return X_STATUS_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamAvatarGetMetadataSignedOutProfileCount, kAvatars,
                    kSketchy);

// Read in xam 17559 (thunk 0x81675358, message 0x600014 of the avatarsyscore
// app 243, handler 0x81982660; the message is {index, output}). It walks the
// profiles that are not signed in, counting down |profile_index| on each that
// has an avatar, and fetches the manifest of the one where it reaches zero.
// When the walk runs out first, the HRESULT is the enumerator's last status
// (ERROR_NO_MORE_FILES, 18, the same one the count handler 0x819825A8 stops
// at) made into 0x80070012, with the output untouched. None are kept here (the
// count is 0), so every index is past the end.
dword_result_t XamAvatarGetMetadataSignedOutProfile_entry(
    dword_t profile_index, pointer_t<X_AVATAR_METADATA> avatar_metadata_ptr,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  const X_HRESULT result = X_HRESULT_FROM_WIN32(X_ERROR_NO_MORE_FILES);
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediateEx(
        overlapped_ptr, X_ERROR_FUNCTION_FAILED, result, 0);
    return X_ERROR_IO_PENDING;
  }
  return result;
}
DECLARE_XAM_EXPORT1(XamAvatarGetMetadataSignedOutProfile, kAvatars, kSketchy);

dword_result_t XamAvatarManifestGetBodyType_entry(
    pointer_t<X_AVATAR_METADATA> avatar_metadata_ptr) {
  if (!avatar_metadata_ptr) {
    return static_cast<uint8_t>(X_AVATAR_BODY_TYPE::Unknown);
  }
  return avatar::ManifestBodyType(
      reinterpret_cast<const uint8_t*>(avatar_metadata_ptr.host_address()));
}
DECLARE_XAM_EXPORT1(XamAvatarManifestGetBodyType, kAvatars, kImplemented);

// Read in xam 17559 (export 1522, 0x816755D0, the whole function): the first
// argument is not used; if the second is not null the xam stores 0 through it,
// and it returns 1.
dword_result_t XamAvatarGetInstrumentation_entry(dword_t unused,
                                                 lpdword_t out_value) {
  if (out_value) {
    *out_value = 0;
  }
  return 1;
}
DECLARE_XAM_EXPORT1(XamAvatarGetInstrumentation, kAvatars, kImplemented);

// XamAvatarGetAssetIcon, read in xam 17559: the handler of message 0x60000B
// (0x81964DD0 -> 0x8196AE88) is GetAssetBinary's 0x8196AB10 with the mode
// argument set to 1 instead of 0. In that mode the name of the resource is
// the URL "%s:%s/global/t.%08x/avataritem/%s/128" (the "AvatarPictureUriRoot"
// and "AvatarPictureUriPort" settings, the title ID and the item's GUID), asked
// of the system app 0xFE: the 128-pixel icon comes from the avatar picture
// service over the network. It stays a stub because the emulator doesn't
// reach out to the network; no title in the collection imports it.
dword_result_t XamAvatarGetAssetIcon_entry(
    lpqword_t unk1, dword_t unk2, lpqword_t unk3, lpqword_t unk4,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr,
                                                X_ERROR_SUCCESS);
    return X_ERROR_IO_PENDING;
  }

  return X_STATUS_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamAvatarGetAssetIcon, kAvatars, kStub);

// XamAvatarGetAssetBinary(id, flags, *size, buffer, overlapped), read in xam
// 17559 (thunk 0x81674B70; handler 0x8196AB10): the old signature here was a
// guess. *size holds the buffer's size going in and the asset's coming out. Only
// installed items (nibble 1 or 2 of id[6]) are given, as the STRB they are; the
// stock pack's is built into a new STRB by the xam and not here, and what the xam
// does for an item that isn't installed (a download) is not.
dword_result_t XamAvatarGetAssetBinary_entry(
    lpvoid_t asset_id, dword_t flags, lpdword_t size_ptr, lpvoid_t buffer,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  X_HRESULT result = X_HRESULT(0x80070057);
  if (asset_id) {
    result = avatar::GetAssetBinary(asset_id.as<const uint8_t*>(), flags,
                                    size_ptr.guest_address(),
                                    buffer.guest_address());
  }
  // As the xam completes it: the HRESULT, and 0x65B for a failure.
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediateEx(
        overlapped_ptr,
        XSUCCEEDED(result) ? X_ERROR_SUCCESS : X_ERROR_FUNCTION_FAILED,
        result, 0);
    return X_ERROR_IO_PENDING;
  }
  return result;
}
DECLARE_XAM_EXPORT1(XamAvatarGetAssetBinary, kAvatars, kSketchy);

void XamAvatarGetInstalledAssetPackageDescription_entry(
    pointer_t<X_ASSET_ID> asset_id_ptr,
    pointer_t<XCONTENT_AGGREGATE_DATA>
        content_data_ptr  // pointer_t<XCONTENT_DATA_INTERNAL>
) {
  if (!asset_id_ptr || !content_data_ptr) {
    return;
  }
  // Every field set: the guest gets no host stack bytes.
  XCONTENT_AGGREGATE_DATA content_data;
  std::memset(&content_data, 0, sizeof(content_data));
  content_data.device_id = static_cast<uint32_t>(DummyDeviceId::HDD);
  content_data.content_type = XContentType::kAvatarItem;
  content_data.xuid = 0;
  content_data.title_id = asset_id_ptr->title_id;
  std::string file_name =
      fmt::format("{:016X}{:08X}{:08X}", uint64_t(asset_id_ptr->data),
                  uint32_t(asset_id_ptr->data2),
                  uint32_t(asset_id_ptr->title_id));
  content_data.set_file_name(file_name);
  *content_data_ptr = content_data;
  XELOGD("Looking for avatar asset: {}", file_name);
}
DECLARE_XAM_EXPORT1(XamAvatarGetInstalledAssetPackageDescription, kAvatars,
                    kSketchy);

void XamAvatarSetMocks_entry() {
  // No-op.
}
DECLARE_XAM_EXPORT1(XamAvatarSetMocks, kAvatars, kStub);

// Animation
const static std::map<uint64_t, std::string> XAnimationTypeMap = {
    // Animation Generic Stand
    {0x0040000000030003, "Animation Generic Stand 0"},
    {0x0040000000040003, "Animation Generic Stand 1"},
    {0x0040000000050003, "Animation Generic Stand 2"},
    {0x0040000000270003, "Animation Generic Stand 3"},
    {0x0040000000280003, "Animation Generic Stand 4"},
    {0x0040000000290003, "Animation Generic Stand 5"},
    {0x00400000002A0003, "Animation Generic Stand 6"},
    {0x00400000002B0003, "Animation Generic Stand 7"},
    // Animation Idle
    {0x0040000000130001, "Animation Male Idle Looks Around"},
    {0x0040000000140001, "Animation Male Idle Stretch"},
    {0x0040000000150001, "Animation Male Idle Shifts Weight"},
    {0x0040000000260001, "Animation Male Idle Checks Hand"},
    {0x0040000000090002, "Animation Female Idle Check Nails"},
    {0x00400000000A0002, "Animation Female Idle Looks Around"},
    {0x00400000000B0002, "Animation Female Idle Shifts Weight"},
    {0x00400000000C0002, "Animation Female Idle Fixes Shoe"},
};

// https://github.com/xenia-canary/xenia-canary/commit/212c99eee2724de15f471148d10197d89794ff32
dword_result_t XamAvatarLoadAnimation_entry(
    lpqword_t asset_id_ptr, dword_t flags, lpvoid_t output,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  /* Notes:
      - unknown[4] & unknown[0] = 0x10000000
      - Calls XMsgStartIORequestEx(0xf3, 0x60000F, overlapped_ptr, stack1, 0x18,
     unknown) 0xf2 12611
  */
  assert_true(asset_id_ptr);

  std::string summary = "Request to load avatar animation: ";

  if (XAnimationTypeMap.contains(*asset_id_ptr)) {
    summary += XAnimationTypeMap.at(*asset_id_ptr);
  } else {
    summary += fmt::format("Unknown animation 0x{:016x}",
                           static_cast<uint64_t>(*asset_id_ptr));
  }

  XELOGD("{}", summary);

  // The ID is the 16-byte asset ID of the animation (mask 0x400000).
  X_HRESULT result =
      output ? avatar::LoadAnimation(reinterpret_cast<const uint8_t*>(
                                         asset_id_ptr.host_address()),
                                     output.guest_address())
             : X_E_INVALIDARG;
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediateEx(
        overlapped_ptr,
        XSUCCEEDED(result) ? X_ERROR_SUCCESS : X_ERROR_FUNCTION_FAILED,
        result, 0);
    return X_ERROR_IO_PENDING;
  }
  return result;
}
DECLARE_XAM_EXPORT1(XamAvatarLoadAnimation, kAvatars, kSketchy);

dword_result_t XamAvatarGenerateMipMaps_entry(
    lpdword_t avatar_assets_ptr, dword_t flags, dword_t buffer_size,
    lpdword_t mip_map_buffer_ptr, pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr,
                                                X_ERROR_SUCCESS);
    return X_ERROR_IO_PENDING;
  }

  return X_STATUS_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamAvatarGenerateMipMaps, kAvatars, kStub);

// Enum: messages 0x60000C, 0x60000D and 0x60000E of the avatarcore app,
// which hands them to the TOC reader of the AvatarAssetPack (0x8196B578,
// 0x8196B6C0, 0x8196B528). The first two arguments of Begin aren't used by
// the reader; the mask, the body type and the flags make the filter.
dword_result_t XamAvatarBeginEnumAssets_entry(
    dword_t unk1, dword_t unk2, dword_t mask, word_t body_type, dword_t flags,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  avatar::BeginAssetEnumeration(mask, uint8_t(body_type), flags,
                                uint32_t(cvars::user_language));
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr,
                                                X_ERROR_SUCCESS);
    return X_ERROR_IO_PENDING;
  }
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamAvatarBeginEnumAssets, kAvatars, kImplemented);

// count is in and out: how many 0x2C4-byte items fit in the buffer, then
// how many were written. 0 ends the walk; xam answers success then too.
dword_result_t XamAvatarEnumAssets_entry(
    lpvoid_t buffer, lpdword_t count,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  X_RESULT result = X_ERROR_SUCCESS;
  if (!buffer || !count) {
    result = X_ERROR_INVALID_PARAMETER;
  } else {
    *count = avatar::EnumerateAssets(buffer.as<uint8_t*>(), *count);
  }
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr, result);
    return X_ERROR_IO_PENDING;
  }
  return result;
}
DECLARE_XAM_EXPORT1(XamAvatarEnumAssets, kAvatars, kImplemented);

dword_result_t XamAvatarEndEnumAssets_entry(
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  avatar::EndAssetEnumeration();
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediate(overlapped_ptr,
                                                X_ERROR_SUCCESS);
    return X_ERROR_IO_PENDING;
  }
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamAvatarEndEnumAssets, kAvatars, kImplemented);

// Other
// XamAvatarWearNow(user, id*, overlapped), read in xam 17559 (thunk 0x81674E60;
// the handler 0x81982890): puts the asset on the user's avatar and writes the
// manifest back to the profile setting (0x63E80044 of the dashboard, with the
// xuid in the manifest at +0x380 and five zero bytes after it). The old
// signature was a guess. In the avatar editor the xam only broadcasts a
// notification (0x80050018): not done here, and nothing is changed.
// XamAvatarWearNow (xam 17559, 0x81674E60).
dword_result_t XamAvatarWearNow_entry(
    dword_t user_index, lpvoid_t asset_id,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  namespace award = util::avatar_award;
  // In the avatar editor nothing is worn here: the xam hands {user, asset id}
  // to the loaded apps and broadcasts it as 0x80050018 (0x81674E8C-0x81674F20),
  // then completes and returns 0 even with an overlapped. The xam keeps the
  // 20 bytes in an 8-slot ring; here each call gets its own, never freed.
  if (kernel_state()->title_id() == kAvatarEditorID) {
    const uint32_t slot = kernel_memory()->SystemHeapAlloc(20);
    if (slot && asset_id) {
      uint8_t* entry = kernel_memory()->TranslateVirtual<uint8_t*>(slot);
      xe::store_and_swap<uint32_t>(entry, user_index);
      std::memcpy(entry + 4, asset_id.as<const uint8_t*>(), 16);
      kernel_state()->BroadcastNotification(
          XNotificationID(award::kWearNowNotification), slot);
    }
    if (overlapped_ptr) {
      kernel_state()->CompleteOverlappedImmediateEx(overlapped_ptr, 0, 0, 0);
    }
    return X_E_SUCCESS;
  }
  // Elsewhere the avatar app's handler (0x81982890) wears it on the profile,
  // and saves it the way XamUserWriteProfileSettings does.
  // XamUserGetXUID(user, 7) first (0x81982540): 0x80070057 for an index
  // past the 4 users (0x816D848C), 0x80070525 for nobody signed in there.
  X_HRESULT result = user_index < XUserMaxUserCount ? X_HRESULT(0x80070525)
                                                    : X_E_INVALIDARG;
  const auto user_profile =
      user_index < XUserMaxUserCount
          ? kernel_state()->xam_state()->GetUserProfile(user_index)
          : nullptr;
  if (!asset_id) {
    result = X_E_INVALIDARG;  // the xam would fault
  } else if (user_profile) {
    bool changed = false;
    result = kernel_state()->xam_state()->user_tracker()->WearAvatarAsset(
        user_profile->xuid(), asset_id.as<const uint8_t*>(), &changed);
    if (changed) {
      const uint32_t user_index_bit = (1u << user_index) & 0xF;
      kernel_state()->BroadcastNotification(
          kXNotificationSystemProfileSettingChanged, user_index_bit);
      kernel_state()->BroadcastNotification(kXNotificationSystemAvatarChanged,
                                            user_index_bit);
    }
  }
  // As the xam completes it: the HRESULT, and 0x65B for a failure.
  if (overlapped_ptr) {
    kernel_state()->CompleteOverlappedImmediateEx(
        overlapped_ptr,
        XSUCCEEDED(result) ? X_ERROR_SUCCESS : X_ERROR_FUNCTION_FAILED, result,
        0);
    return X_ERROR_IO_PENDING;
  }
  return result;
}
DECLARE_XAM_EXPORT1(XamAvatarWearNow, kAvatars, kSketchy);

// Read in xam 17559 (export 1526, 0x8169D2F0, tail-calling 0x8169C308 with the
// object kept at 0x81A9F850). When that object has an awarded asset waiting
// (+4636 not zero) it copies its name (+5748) into |name_out|, with the size
// the title gave, stores the value at +4648 through |value_out| if that isn't
// null, and returns 1; otherwise it returns 0 and touches nothing. No awards
// are kept here, so there never is one waiting.
dword_result_t XamAvatarReinstallAwardedAsset_entry(lpstring_t name_out,
                                                    dword_t name_size,
                                                    lpdword_t value_out) {
  return 0;
}
DECLARE_XAM_EXPORT1(XamAvatarReinstallAwardedAsset, kAvatars, kSketchy);

}  // namespace xam
}  // namespace kernel
}  // namespace xe

DECLARE_XAM_EMPTY_REGISTER_EXPORTS(Avatar);
