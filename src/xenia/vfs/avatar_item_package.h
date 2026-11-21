/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_VFS_AVATAR_ITEM_PACKAGE_H_
#define XENIA_VFS_AVATAR_ITEM_PACKAGE_H_

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <vector>

#include "xenia/vfs/devices/stfs_xbox.h"
#include "xenia/vfs/devices/xcontent_container_device.h"
#include "xenia/vfs/entry.h"
#include "xenia/vfs/file.h"

namespace xe {
namespace vfs {

// An installed avatar item is a package of content type 0x9000 (read on real
// items from The Gunstringer's AvatarAwards: xam 17559 describes it the same
// way, 0x816756D0). Its header names the asset by its 16 byte id
// (avatar_asset_data.asset_id), and the one file inside, asset_V2.bin on those,
// is the asset's STRB with no header before it.
//
// The STRB format GUID, to tell the file from anything else in the package.
constexpr uint8_t kStrbMagic[4] = {'S', 'T', 'R', 'B'};
constexpr uint8_t kStrbFormatGuid[16] = {0x59, 0xBD, 0xE0, 0x8B, 0x49, 0x09,
                                         0x4E, 0xE4, 0xB9, 0x91, 0xAD, 0xA8,
                                         0x7B, 0x7C, 0x0B, 0x6B};

inline bool LooksLikeStrb(const std::vector<uint8_t>& data) {
  return data.size() > 0x1D && !std::memcmp(data.data(), kStrbMagic, 4) &&
         data[4] == 1 &&
         !std::memcmp(data.data() + 6, kStrbFormatGuid, sizeof(kStrbFormatGuid));
}

// The asset id a package's header names, or false when it isn't a package.
inline bool ReadAvatarItemAssetId(const std::filesystem::path& package,
                                  uint8_t out_id[16]) {
  auto header = XContentContainerDevice::ReadContainerHeader(package);
  if (!header || !header->content_header.is_magic_valid()) {
    return false;
  }
  std::memcpy(out_id,
              header->content_metadata.metadata_v2.avatar_asset_data.asset_id,
              16);
  return true;
}

// Reads the STRB of the avatar item in |package| when it is the item
// |asset_id|. False when the package is for another asset, or has no STRB.
inline bool ReadAvatarItemStrb(const std::filesystem::path& package,
                               const uint8_t asset_id[16],
                               std::vector<uint8_t>* out) {
  uint8_t package_id[16];
  if (!ReadAvatarItemAssetId(package, package_id) ||
      std::memcmp(package_id, asset_id, 16) != 0) {
    return false;
  }
  std::unique_ptr<Device> device =
      XContentContainerDevice::CreateContentDevice("", package);
  if (!device || !device->Initialize()) {
    return false;
  }
  Entry* root = device->ResolvePath("");
  if (!root) {
    return false;
  }
  for (const auto& child : root->children()) {
    if (child->attributes() & kFileAttributeDirectory) {
      continue;
    }
    File* file = nullptr;
    if (child->Open(FileAccess::kFileReadData, &file) != X_STATUS_SUCCESS) {
      continue;
    }
    std::vector<uint8_t> data(child->size());
    size_t read = 0;
    const X_STATUS status = file->ReadSync(data, 0, &read);
    file->Destroy();
    if (status != X_STATUS_SUCCESS || read != data.size() ||
        !LooksLikeStrb(data)) {
      continue;
    }
    *out = std::move(data);
    return true;
  }
  return false;
}

}  // namespace vfs
}  // namespace xe

#endif  // XENIA_VFS_AVATAR_ITEM_PACKAGE_H_
