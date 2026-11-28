/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <array>
#include <string>

#include "xenia/base/logging.h"
#include "xenia/base/memory.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/avatar_asset_enum.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xam/xam_private.h"
#include "xenia/kernel/xam/xam_state.h"
#include "xenia/kernel/xenumerator.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {
namespace xam {

namespace asset_enum = util::avatar_asset_enum;

// The avatar award enumerator (xam 17559 0x802, 0x81670040): the title GPD's
// section 6 read at each XamEnumerate (0xB0070, 0x819082C8).
class XAvatarAssetEnumerator : public XEnumerator {
 public:
  XAvatarAssetEnumerator(KernelState* kernel_state, uint32_t item_count,
                         uint32_t user_index, uint32_t title_id,
                         uint32_t flags, uint32_t start, bool has_xuid)
      : XEnumerator(kernel_state, item_count,
                    asset_enum::BufferSize(1, flags)),
        item_count_(item_count),
        user_index_(user_index),
        title_id_(title_id),
        flags_(flags),
        start_(start),
        has_xuid_(has_xuid) {}

  uint32_t WriteItems(uint8_t* buffer_data, uint32_t buffer_size,
                      uint32_t* written_count) override {
    if (written_count) {
      *written_count = 0;
    }
    // 0x81908314: the user must still be signed in, with or without a xuid.
    const auto profile =
        kernel_state()->xam_state()->GetUserProfile(user_index_);
    if (!profile) {
      return asset_enum::kInvalidParameter;
    }
    if (uint64_t(buffer_size) <
        uint64_t(item_count_) * asset_enum::kRecordBytes) {
      return asset_enum::kInsufficientBuffer;
    }
    // A xuid asks Xbox Live (0x8190EC20, service 0x714); every failure there,
    // offline included, comes back as no more items (0x819083D8).
    if (has_xuid_) {
      return asset_enum::kNoMoreFiles;
    }
    std::vector<std::vector<uint8_t>> entries;
    profile->GetTitleAvatarAwardEntries(title_id_, entries);
    const uint32_t guest_buffer =
        kernel_state()->memory()->HostToGuestVirtual(buffer_data);
    const auto result =
        asset_enum::WriteRecords(buffer_data, guest_buffer, buffer_size,
                                 item_count_, flags_, start_, entries);
    if (result.status == asset_enum::kSuccess) {
      start_ += result.consumed;
      if (written_count) {
        *written_count = result.written;
      }
    }
    return result.status;
  }

 private:
  const uint32_t item_count_;
  const uint32_t user_index_;
  const uint32_t title_id_;
  const uint32_t flags_;
  uint32_t start_;
  const bool has_xuid_;
};

// Returns 87 for a bad argument, the handle's error if it can't be made, and
// 1627 with *handle = -1 when no xuid is given and the user isn't signed in
// (0x81670138; the 0xB0009 handler fails with 0x80070490). *buffer_size is
// written before that check (0x8167011C).
dword_result_t XamUserCreateAvatarAssetEnumerator_entry(
    dword_t user_index, dword_t title_id, qword_t xuid, dword_t flags,
    dword_t start_index, dword_t item_count, lpdword_t buffer_size_ptr,
    lpdword_t handle_ptr) {
  if (user_index >= XUserMaxUserCount || !item_count || !buffer_size_ptr ||
      !handle_ptr) {
    return X_ERROR_INVALID_PARAMETER;
  }
  // 0x81907D00: 0 is the running title. 0xFFFE07D2 is resolved to a title
  // only by the dashboard's launch context, which Kixenia doesn't have.
  uint32_t resolved_title = title_id ? uint32_t(title_id)
                                     : kernel_state()->title_id();
  if (resolved_title == 0xFFFE07D2) {
    resolved_title = 0;
  }
  auto e = object_ref<XAvatarAssetEnumerator>(new XAvatarAssetEnumerator(
      kernel_state(), item_count, user_index, resolved_title, flags,
      start_index, xuid != 0));
  auto result = e->Initialize(user_index, 0xFB, 0xB0070, 0xB000B, 0);
  if (XFAILED(result)) {
    return result;
  }
  *buffer_size_ptr = asset_enum::BufferSize(item_count, flags);
  if (!xuid && !kernel_state()->xam_state()->GetUserProfile(
                   static_cast<uint32_t>(user_index))) {
    kernel_state()->object_table()->ReleaseHandle(e->handle());
    *handle_ptr = 0xFFFFFFFF;
    return X_ERROR_FUNCTION_FAILED;
  }
  *handle_ptr = e->handle();
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamUserCreateAvatarAssetEnumerator, kAvatars,
                    kImplemented);

// XamLaunchAvatarEditor (xam 17559, 0x816E2ED0): the editor's launch data is
// 268 bytes, {'EPIX', user, arg2, WCHAR command[128]}, the command copied as
// wcsncpy does and its last character forced to 0. L"award" opens the editor
// on the awards list (AvatarEditor.xex 0x920ED998). Neither argument is
// checked here; the editor takes the user to its enumerator.
dword_result_t XamLaunchAvatarEditor_entry(dword_t user_index, dword_t arg2,
                                           lpvoid_t command_ptr) {
  std::array<uint8_t, 268> block = {};
  xe::store_and_swap<uint32_t>(block.data(), 0x45504958);  // 'EPIX'
  xe::store_and_swap<uint32_t>(block.data() + 4, user_index);
  xe::store_and_swap<uint32_t>(block.data() + 8, arg2);
  std::string command;
  if (command_ptr) {
    const uint8_t* source = command_ptr.as<const uint8_t*>();
    for (size_t i = 0; i < 128; ++i) {
      const uint8_t hi = source[2 * i];
      const uint8_t lo = source[2 * i + 1];
      if (!hi && !lo) {
        break;
      }
      block[12 + 2 * i] = hi;
      block[12 + 2 * i + 1] = lo;
      command.push_back(hi ? '?' : char(lo));
    }
    block[12 + 2 * 127] = 0;
    block[12 + 2 * 127 + 1] = 0;
  }
  XELOGI("XamLaunchAvatarEditor: user {}, arg2 {}, command \"{}\"",
         uint32_t(user_index), uint32_t(arg2), command);
  // 0x816E2F30: no flags.
  return xeXdfLaunchNewImageFromCache("AvatarEditor.xex", block.data(),
                                      uint32_t(block.size()), 0);
}
DECLARE_XAM_EXPORT1(XamLaunchAvatarEditor, kAvatars, kSketchy);

}  // namespace xam
}  // namespace kernel
}  // namespace xe

DECLARE_XAM_EMPTY_REGISTER_EXPORTS(AvatarAward);
