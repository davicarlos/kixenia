/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2021 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/apps/xgi_app.h"
#include "xenia/kernel/xsession.h"

#include <filesystem>
#include <fstream>
#include <set>
#include <vector>

#include "third_party/fmt/include/fmt/format.h"
#include "xenia/base/logging.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/xam/content_manager.h"
#include "xenia/kernel/xam/user_tracker.h"
#include "xenia/kernel/xam/xam_state.h"
#include "xenia/vfs/devices/host_path_entry.h"
#include "xenia/vfs/devices/xcontent_container_device.h"
#include "xenia/vfs/file.h"

namespace xe {
namespace kernel {
namespace xam {
namespace apps {
/*
 * Most of the structs below were found in the Source SDK, provided as stubs.
 * Specifically, they can be found in the Source 2007 SDK and the Alien Swarm
 * Source SDK. Both are available on Steam for free. A GitHub mirror of the
 * Alien Swarm SDK can be found here:
 * https://github.com/NicolasDe/AlienSwarm/blob/master/src/common/xbox/xboxstubs.h
 */

struct X_USER_ACHIEVEMENT {
  xe::be<uint32_t> user_index;
  xe::be<uint32_t> achievement_id;
};
static_assert_size(X_USER_ACHIEVEMENT, 0x8);

struct XGI_WRITEACHIEVEMENT {
  xe::be<uint32_t> num_achievements;
  xe::be<uint32_t> achievements_ptr;  // X_USER_ACHIEVEMENT*
};
static_assert_size(XGI_WRITEACHIEVEMENT, 0x8);

struct X_USER_AVATAR_ASSET {
  xe::be<uint32_t> user_index;
  xe::be<uint32_t> award_id;
};
static_assert_size(X_USER_AVATAR_ASSET, 0x8);

struct XGI_AWARD_AVATAR_ASSETS {
  xe::be<uint32_t> num_assets;
  xe::be<uint32_t> assets_ptr;  // X_USER_AVATAR_ASSET*
};
static_assert_size(XGI_AWARD_AVATAR_ASSETS, 0x8);

namespace {

bool ReadWholeEntry(vfs::Entry* entry, std::vector<uint8_t>* out) {
  vfs::File* file = nullptr;
  if (entry->Open(vfs::FileAccess::kFileReadData, &file) != X_STATUS_SUCCESS) {
    return false;
  }
  out->resize(entry->size());
  size_t read = 0;
  const X_STATUS status = file->ReadSync(*out, 0, &read);
  file->Destroy();
  return status == X_STATUS_SUCCESS && read == out->size();
}

// The title's AvatarAwards package (on the disc, else in the title update) as
// a host file, copied out first when it is inside an image.
std::filesystem::path FindAvatarAwardsPackage(KernelState* kernel_state,
                                              const char* root) {
  auto entry = kernel_state->file_system()->ResolvePath(
      fmt::format("{}:\\AvatarAwards", root));
  if (!entry || (entry->attributes() & vfs::kFileAttributeDirectory)) {
    return {};
  }
  if (auto host_entry = dynamic_cast<vfs::HostPathEntry*>(entry)) {
    return host_entry->host_path();
  }
  std::vector<uint8_t> data;
  if (!ReadWholeEntry(entry, &data)) {
    return {};
  }
  const std::filesystem::path copy =
      std::filesystem::temp_directory_path() /
      fmt::format("xenia-avatar-awards-{}-{:08X}", root,
                  kernel_state->title_id());
  std::ofstream out(copy, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(data.data()), data.size());
  return out.good() ? copy : std::filesystem::path();
}

// Installs an earned avatar award's item, as xam 17559 does (0x81909D30,
// 0x819080E0): the title's AvatarAwards package holds one package per award,
// named after the asset id as a GUID with ".acp", which already is the avatar
// item (content type 0x9000). It is copied whole into the content storage,
// named after the same 16 bytes as %016X%016X, under the asset's title and no
// xuid, where avatar assets are looked up.
void InstallAvatarAward(KernelState* kernel_state,
                        const AvatarAwardTableEntry* award) {
  const uint8_t* id = award->asset_id;
  auto* content = kernel_state->content_manager();
  if (!content) {
    return;
  }
  XCONTENT_AGGREGATE_DATA data;
  std::memset(&data, 0, sizeof(data));
  data.device_id = 1;
  data.content_type = XContentType::kAvatarItem;
  std::string name;
  for (int i = 0; i < 16; ++i) {
    name += fmt::format("{:02X}", id[i]);
  }
  data.set_file_name(name);
  data.set_display_name(u"");
  data.xuid = 0;
  data.title_id = xe::load_and_swap<uint32_t>(id + 12);
  std::filesystem::path target;
  if (!content->GetPackageTargetPath(0, data, &target)) {
    return;
  }
  if (std::filesystem::exists(target)) {
    return;
  }

  const std::string acp = fmt::format(
      "{:02x}{:02x}{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}-{:02x}{:02x}-"
      "{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}.acp",
      id[0], id[1], id[2], id[3], id[4], id[5], id[6], id[7], id[8], id[9],
      id[10], id[11], id[12], id[13], id[14], id[15]);
  for (const char* root : {"game", "update"}) {
    const auto package = FindAvatarAwardsPackage(kernel_state, root);
    if (package.empty()) {
      continue;
    }
    std::unique_ptr<vfs::Device> device =
        vfs::XContentContainerDevice::CreateContentDevice("", package);
    if (!device || !device->Initialize()) {
      continue;
    }
    vfs::Entry* item = device->ResolvePath(acp);
    std::vector<uint8_t> bytes;
    if (!item || !ReadWholeEntry(item, &bytes)) {
      continue;
    }
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (out.good()) {
      XELOGI("Avatar award: installed {} ({} bytes)", acp, bytes.size());
    } else {
      XELOGE("Avatar award: could not write {}", acp);
    }
    return;
  }
  XELOGW("Avatar award: {} is not in the title's AvatarAwards", acp);
}

}  // namespace

void AwardAvatarAssets(
    KernelState* kernel_state,
    const std::vector<std::pair<uint32_t, uint32_t>>& awards) {
  auto* tracker = kernel_state->xam_state()->user_tracker();
  std::set<uint32_t> awarded;
  for (const auto& [user_index, award_id] : awards) {
    const auto user = kernel_state->xam_state()->GetUserProfile(user_index);
    if (!user) {
      continue;
    }
    tracker->AwardAvatarAsset(user->xuid(), award_id);
    awarded.insert(award_id);
  }
  for (const uint32_t award_id : awarded) {
    for (const auto* award : tracker->GetAvatarAwardDefinitions(award_id)) {
      InstallAvatarAward(kernel_state, award);
    }
  }
}

struct XGI_XUSER_GET_PROPERTY {
  xe::be<uint32_t> user_index;
  xe::be<uint32_t> unused;
  xe::be<uint64_t> xuid;  // If xuid is 0 then user_index is used.
  xe::be<uint32_t>
      property_size_ptr;  // Normally filled with sizeof(XUSER_PROPERTY), with
                          // exception of binary and wstring type.
  xe::be<uint32_t> context_address;
  xe::be<uint32_t> property_address;
};
static_assert_size(XGI_XUSER_GET_PROPERTY, 0x20);

struct XGI_XUSER_SET_CONTEXT {
  xe::be<uint32_t> user_index;
  xe::be<uint32_t> unused;
  xe::be<uint64_t> xuid;
  XUSER_CONTEXT context;
};
static_assert_size(XGI_XUSER_SET_CONTEXT, 0x18);

struct XGI_XUSER_SET_PROPERTY {
  xe::be<uint32_t> user_index;
  xe::be<uint32_t> unused;
  xe::be<uint64_t> xuid;
  xe::be<uint32_t> property_id;
  xe::be<uint32_t> data_size;
  xe::be<uint32_t> data_address;
};
static_assert_size(XGI_XUSER_SET_PROPERTY, 0x20);

struct XUSER_STATS_VIEW {
  xe::be<uint32_t> ViewId;
  xe::be<uint32_t> TotalViewRows;
  xe::be<uint32_t> NumRows;
  xe::be<uint32_t> pRows;
};

struct XUSER_STATS_COLUMN {
  xe::be<uint16_t> ColumnId;
  X_USER_DATA Value;
};

struct XUSER_STATS_RESET {
  xe::be<uint32_t> user_index;
  xe::be<uint32_t> view_id;
};

struct XUSER_ANID {
  xe::be<uint32_t> user_index;
  xe::be<uint32_t> cchAnIdBuffer;
  xe::be<uint32_t> pszAnIdBuffer;
  xe::be<uint32_t> value_const;  // 1
};

XgiApp::XgiApp(KernelState* kernel_state) : App(kernel_state, 0xFB) {}

// http://mb.mirage.org/bugzilla/xliveless/main.c

X_HRESULT XgiApp::DispatchMessageSync(uint32_t message, uint32_t buffer_ptr,
                                      uint32_t buffer_length) {
  // NOTE: buffer_length may be zero or valid.
  auto buffer = memory_->TranslateVirtual(buffer_ptr);
  switch (message) {
    case 0x000B0006: {
      assert_true(!buffer_length ||
                  buffer_length == sizeof(XGI_XUSER_SET_CONTEXT));
      const XGI_XUSER_SET_CONTEXT* xgi_context =
          reinterpret_cast<const XGI_XUSER_SET_CONTEXT*>(buffer);

      XELOGD("XGIUserSetContext({:08X}, ID: {:08X}, Value: {:08X})",
             xgi_context->user_index.get(),
             xgi_context->context.context_id.get(),
             xgi_context->context.value.get());

      UserProfile* user = nullptr;
      if (xgi_context->xuid != 0) {
        user = kernel_state_->xam_state()->GetUserProfile(xgi_context->xuid);
      } else {
        user =
            kernel_state_->xam_state()->GetUserProfile(xgi_context->user_index);
      }

      if (user) {
        kernel_state_->xam_state()->user_tracker()->UpdateContext(
            user->xuid(), xgi_context->context.context_id,
            xgi_context->context.value);
      }
      return X_E_SUCCESS;
    }
    case 0x000B0007: {
      assert_true(!buffer_length ||
                  buffer_length == sizeof(XGI_XUSER_SET_PROPERTY));
      const XGI_XUSER_SET_PROPERTY* xgi_property =
          reinterpret_cast<const XGI_XUSER_SET_PROPERTY*>(buffer);

      XELOGD("XGIUserSetPropertyEx({:08X}, {:08X}, {}, {:08X})",
             xgi_property->user_index.get(), xgi_property->property_id.get(),
             xgi_property->data_size.get(), xgi_property->data_address.get());

      UserProfile* user = nullptr;
      if (xgi_property->xuid != 0) {
        user = kernel_state_->xam_state()->GetUserProfile(xgi_property->xuid);
      } else {
        user = kernel_state_->xam_state()->GetUserProfile(
            xgi_property->user_index);
      }

      if (user) {
        Property property(
            xgi_property->property_id,
            Property::get_valid_data_size(xgi_property->property_id,
                                          xgi_property->data_size),
            memory_->TranslateVirtual<uint8_t*>(xgi_property->data_address));

        kernel_state_->xam_state()->user_tracker()->AddProperty(user->xuid(),
                                                                &property);
      }
      return X_E_SUCCESS;
    }
    case 0x000B0008: {
      assert_true(!buffer_length ||
                  buffer_length == sizeof(X_USER_ACHIEVEMENT));

      const XGI_WRITEACHIEVEMENT* write_achievements =
          reinterpret_cast<const XGI_WRITEACHIEVEMENT*>(buffer);

      const X_USER_ACHIEVEMENT* achievements =
          memory_->TranslateVirtual<X_USER_ACHIEVEMENT*>(
              write_achievements->achievements_ptr);

      XELOGD("XGIUserWriteAchievements({:08X}, {:08X})",
             write_achievements->num_achievements.get(),
             write_achievements->achievements_ptr.get());

      for (uint32_t i = 0; i < write_achievements->num_achievements; i++) {
        const X_USER_ACHIEVEMENT& achievement = achievements[i];

        kernel_state_->achievement_manager()->EarnAchievement(
            achievement.user_index, kernel_state_->title_id(),
            achievement.achievement_id);
      }

      return X_E_SUCCESS;
    }
    case 0x000B0010: {
      XELOGD("XSessionCreate({:08X}, {:08X})", buffer_ptr, buffer_length);
      assert_true(!buffer_length || buffer_length == 28);
      // Sequence:
      // - XamSessionCreateHandle
      // - XamSessionRefObjByHandle
      // - [this]
      // - CloseHandle
      uint32_t session_ptr = xe::load_and_swap<uint32_t>(buffer + 0x0);
      uint32_t flags = xe::load_and_swap<uint32_t>(buffer + 0x4);
      uint32_t num_slots_public = xe::load_and_swap<uint32_t>(buffer + 0x8);
      uint32_t num_slots_private = xe::load_and_swap<uint32_t>(buffer + 0xC);
      uint32_t user_index = xe::load_and_swap<uint32_t>(buffer + 0x10);
      uint32_t session_info_ptr = xe::load_and_swap<uint32_t>(buffer + 0x14);
      uint32_t nonce_ptr = xe::load_and_swap<uint32_t>(buffer + 0x18);

      XELOGD(
          "XGISessionCreateImpl({:08X}, {:08X}, {}, {}, {:08X}, {:08X}, "
          "{:08X})",
          session_ptr, flags, num_slots_public, num_slots_private, user_index,
          session_info_ptr, nonce_ptr);

      // 584107FB expects offline session creation using flags 0 to succeed
      // while offline.
      // 58410889 expects stats session creation failure while offline.
      //
      // Presence, stats and matchmaking need the creating user signed in to
      // Live.
      constexpr uint32_t kLiveFlags = SessionFlags::PRESENCE |
                                      SessionFlags::STATS |
                                      SessionFlags::MATCHMAKING;
      const UserProfile* user =
          kernel_state_->xam_state()->GetUserProfile(user_index);
      const bool live =
          user && user->signin_state() ==
                      static_cast<uint32_t>(SignInState::SignedInToLive);
      if (flags & kLiveFlags && !live) {
        return 0x80155209;  // X_ONLINE_E_SESSION_NOT_LOGGED_ON
      }
      // Arbitrated peer networking needs the multiplayer privilege, which only
      // Live users hold.
      if (flags & SessionFlags::PEER_NETWORK &&
          flags & SessionFlags::ARBITRATION && !live) {
        return 0x80155201;  // X_ONLINE_E_SESSION_INSUFFICIENT_PRIVILEGES
      }

      auto session = XSession::FromGuest(kernel_state_, session_ptr);
      if (!session) {
        return X_E_INVALIDARG;
      }
      return session->Create(flags, user_index, num_slots_public,
                             num_slots_private, session_info_ptr, nonce_ptr);
    }
    case 0x000B0011: {
      XELOGD("XGISessionDelete({:08X}, {:08X})", buffer_ptr, buffer_length);
      auto session = XSession::FromGuest(kernel_state_,
                                         xe::load_and_swap<uint32_t>(buffer));
      if (!session) {
        return X_E_INVALIDARG;
      }
      return session->DeleteSession();
    }
    case 0x000B0012: {
      assert_true(buffer_length == 0x14);
      uint32_t session_ptr = xe::load_and_swap<uint32_t>(buffer + 0x0);
      uint32_t user_count = xe::load_and_swap<uint32_t>(buffer + 0x4);
      uint32_t xuid_array = xe::load_and_swap<uint32_t>(buffer + 0x8);
      uint32_t user_index_array = xe::load_and_swap<uint32_t>(buffer + 0xC);
      uint32_t private_slots_array = xe::load_and_swap<uint32_t>(buffer + 0x10);

      // No user indices means remote users join by XUID.
      XELOGD("XGISessionJoin({:08X}, {}, {:08X}, {:08X}, {:08X})", session_ptr,
             user_count, xuid_array, user_index_array, private_slots_array);
      if (auto session = XSession::FromGuest(kernel_state_, session_ptr)) {
        session->Join(user_count, xuid_array, user_index_array,
                      private_slots_array);
      }
      return X_E_SUCCESS;
    }
    case 0x000B0013: {
      assert_true(buffer_length == 0x14);
      uint32_t session_ptr = xe::load_and_swap<uint32_t>(buffer + 0x0);
      uint32_t count = xe::load_and_swap<uint32_t>(buffer + 0x4);
      uint32_t xuid_array = xe::load_and_swap<uint32_t>(buffer + 0x8);
      uint32_t user_index_array = xe::load_and_swap<uint32_t>(buffer + 0xC);

      // No user indices means remote users leave by XUID.
      XELOGD("XGISessionLeave({:08X}, {}, {:08X}, {:08X})", session_ptr, count,
             xuid_array, user_index_array);
      if (auto session = XSession::FromGuest(kernel_state_, session_ptr)) {
        session->Leave(count, xuid_array, user_index_array);
      }
      return X_E_SUCCESS;
    }
    case 0x000B0014: {
      XELOGD("XSessionStart({:08X})", buffer_ptr);
      if (auto session = XSession::FromGuest(
              kernel_state_, xe::load_and_swap<uint32_t>(buffer))) {
        session->Start();
      }
      return X_STATUS_SUCCESS;
    }
    case 0x000B0015: {
      XELOGD("XSessionEnd({:08X}, {:08X})", buffer_ptr, buffer_length);
      if (auto session = XSession::FromGuest(
              kernel_state_, xe::load_and_swap<uint32_t>(buffer))) {
        session->End();
      }
      return X_STATUS_SUCCESS;
    }
    case 0x000B0018: {
      assert_true(!buffer_length || buffer_length == 0x10);
      uint32_t session_ptr = xe::load_and_swap<uint32_t>(buffer + 0x0);
      uint32_t flags = xe::load_and_swap<uint32_t>(buffer + 0x4);
      uint32_t max_public_slots = xe::load_and_swap<uint32_t>(buffer + 0x8);
      uint32_t max_private_slots = xe::load_and_swap<uint32_t>(buffer + 0xC);
      XELOGD("XSessionModify({:08X}, {:08X}, {}, {})", session_ptr, flags,
             max_public_slots, max_private_slots);
      auto session = XSession::FromGuest(kernel_state_, session_ptr);
      if (!session) {
        return X_E_INVALIDARG;
      }
      return session->Modify(flags, max_public_slots, max_private_slots);
    }
    case 0x000B001D: {
      assert_true(!buffer_length || buffer_length == 0x18);
      uint32_t session_ptr = xe::load_and_swap<uint32_t>(buffer + 0x0);
      uint32_t size_ptr = xe::load_and_swap<uint32_t>(buffer + 0x4);
      uint32_t details_ptr = xe::load_and_swap<uint32_t>(buffer + 0x8);
      XELOGD("XSessionGetDetails({:08X}, {:08X}, {:08X})", session_ptr,
             size_ptr, details_ptr);
      auto session = XSession::FromGuest(kernel_state_, session_ptr);
      if (!session) {
        return X_E_INVALIDARG;
      }
      return session->GetDetails(size_ptr, details_ptr);
    }
    case 0x000B0021: {
      XELOGD("XUserReadStats");

      struct XUserReadStats {
        xe::be<uint32_t> titleId;
        xe::be<uint32_t> xuids_count;
        xe::be<uint32_t> xuids_guest_address;
        xe::be<uint32_t> specs_count;
        xe::be<uint32_t> specs_guest_address;
        xe::be<uint32_t> results_size;
        xe::be<uint32_t> results_guest_address;
      }* data = reinterpret_cast<XUserReadStats*>(buffer);

      return 0x80151802;  // X_ONLINE_E_LOGON_NOT_LOGGED_ON
    }
    case 0x000B0036: {
      // Called after opening xbox live arcade and clicking on xbox live v5759
      // to 5787 and called after clicking xbox live in the game library from
      // v6683 to v6717
      // Does not get sent a buffer
      XELOGD("XInvalidateGamerTileCache, unimplemented");
      return X_E_FAIL;
    }
    case 0x000B003D: {
      // Used in 5451082A, 5553081E
      // XUserGetCachedANID
      XELOGI("XUserGetANID({:08X}, {:08X}), implemented in netplay", buffer_ptr,
             buffer_length);
      return X_E_FAIL;
    }
    case 0x000B0041: {
      assert_true(!buffer_length ||
                  buffer_length == sizeof(XGI_XUSER_GET_PROPERTY));
      const XGI_XUSER_GET_PROPERTY* xgi_property =
          reinterpret_cast<const XGI_XUSER_GET_PROPERTY*>(buffer);

      UserProfile* user = nullptr;
      if (xgi_property->xuid != 0) {
        user = kernel_state_->xam_state()->GetUserProfile(xgi_property->xuid);
      } else {
        user = kernel_state_->xam_state()->GetUserProfile(
            xgi_property->user_index);
      }

      if (!user) {
        XELOGD(
            "XGIUserGetProperty - Invalid user provided: Index: {:08X} XUID: "
            "{:16X}",
            xgi_property->user_index.get(), xgi_property->xuid.get());
        return X_E_NOTFOUND;
      }

      // Process context
      if (xgi_property->context_address) {
        XUSER_CONTEXT* context = memory_->TranslateVirtual<XUSER_CONTEXT*>(
            xgi_property->context_address);

        XELOGD("XGIUserGetProperty - Context requested: {:08X} XUID: {:16X}",
               context->context_id.get(), user->xuid());

        auto context_value =
            kernel_state_->xam_state()->user_tracker()->GetUserContext(
                user->xuid(), context->context_id);

        if (!context_value) {
          return X_E_INVALIDARG;
        }

        context->value = context_value.value();
        return X_E_SUCCESS;
      }

      if (!xgi_property->property_size_ptr || !xgi_property->property_address) {
        return X_E_INVALIDARG;
      }

      // Process property
      XUSER_PROPERTY* property = memory_->TranslateVirtual<XUSER_PROPERTY*>(
          xgi_property->property_address);

      XELOGD("XGIUserGetProperty - Property requested: {:08X} XUID: {:16X}",
             property->property_id.get(), user->xuid());

      return kernel_state_->xam_state()->user_tracker()->GetProperty(
          user->xuid(),
          memory_->TranslateVirtual<uint32_t*>(xgi_property->property_size_ptr),
          property);
    }
    case 0x000B0071: {
      assert_true(!buffer_length ||
                  buffer_length == sizeof(XGI_AWARD_AVATAR_ASSETS));
      const XGI_AWARD_AVATAR_ASSETS* award_avatar_assets =
          reinterpret_cast<const XGI_AWARD_AVATAR_ASSETS*>(buffer);

      XELOGD("XUserAwardAvatarAssets({:08X}, {:08X})",
             award_avatar_assets->num_assets.get(),
             award_avatar_assets->assets_ptr.get());

      const X_USER_AVATAR_ASSET* avatar_assets =
          memory_->TranslateVirtual<X_USER_AVATAR_ASSET*>(
              award_avatar_assets->assets_ptr);

      // xam 17559 (0x8190A3E8): every user index is checked first, then
      // each user's profile records the award, then the items are installed
      // once.
      for (uint32_t i = 0; i < award_avatar_assets->num_assets; i++) {
        if (avatar_assets[i].user_index >= 4) {
          return X_E_NOTFOUND;
        }
      }
      std::vector<std::pair<uint32_t, uint32_t>> awards;
      for (uint32_t i = 0; i < award_avatar_assets->num_assets; i++) {
        awards.emplace_back(avatar_assets[i].user_index,
                            avatar_assets[i].award_id);
      }
      AwardAvatarAssets(kernel_state_, awards);

      return X_E_SUCCESS;
    }
  }
  XELOGE(
      "Unimplemented XGI message app={:08X}, msg={:08X}, arg1={:08X}, "
      "arg2={:08X}",
      app_id(), message, buffer_ptr, buffer_length);
  return X_E_FAIL;
}

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace xe
