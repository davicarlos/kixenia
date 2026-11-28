/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/util/game_avatar_awards.h"

#include <atomic>
#include <cstddef>
#include <fstream>
#include <memory>
#include <random>
#include <system_error>

#include "third_party/fmt/include/fmt/format.h"
#include "xenia/base/cvar.h"
#include "xenia/base/string.h"
#include "xenia/kernel/util/avatar_award.h"
#include "xenia/vfs/avatar_item_package.h"
#include "xenia/vfs/devices/stfs_xbox.h"
#include "xenia/vfs/devices/xcontent_container_device.h"
#include "xenia/vfs/entry.h"
#include "xenia/vfs/file.h"

DECLARE_int32(user_language);

namespace xe {
namespace kernel {
namespace util {

static_assert(offsetof(vfs::XContentContainerHeader,
                       content_metadata.metadata_v2.avatar_asset_data
                           .asset_id) == avatar_award::kAcpAssetIdOffset);

namespace {

bool ReadWhole(vfs::Entry* entry, std::vector<uint8_t>* out) {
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

// The .acp is a package inside a package: the device only mounts host files,
// so it is copied out to a temporary file first.
void ReadPackageFiles(const std::vector<uint8_t>& package,
                      GameAvatarAward* award) {
  // Another process may be doing the same: a random tag keeps them apart.
  static const uint32_t tag = std::random_device()();
  static std::atomic<uint32_t> serial = 0;
  const std::filesystem::path copy =
      std::filesystem::temp_directory_path() /
      fmt::format("xenia-avatar-award-{:08X}-{}.acp", tag,
                  serial.fetch_add(1));
  {
    std::ofstream out(copy, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(package.data()), package.size());
    if (!out.good()) {
      std::error_code ec;
      std::filesystem::remove(copy, ec);
      return;
    }
  }
  std::vector<uint8_t>& icon = award->icon_png;
  {
    std::unique_ptr<vfs::Device> device =
        vfs::XContentContainerDevice::CreateContentDevice("", copy);
    if (device && device->Initialize()) {
      if (vfs::Entry* root = device->ResolvePath("")) {
        for (const auto& child : root->children()) {
          if (!(child->attributes() & vfs::kFileAttributeDirectory) &&
              avatar_award::IsAcpIconName(child->name())) {
            if (!ReadWhole(child.get(), &icon)) {
              icon.clear();
            }
            break;
          }
        }
      }
    }
  }
  if (!vfs::ReadAvatarItemStrb(copy, award->asset_id, &award->strb)) {
    award->strb.clear();
  }
  if (auto header = vfs::XContentContainerDevice::ReadContainerHeader(copy)) {
    const auto& metadata = header->content_metadata;
    XLanguage language = XLanguage(cvars::user_language);
    if (language == XLanguage::kInvalid ||
        language >= XLanguage::kMaxLanguages ||
        metadata.display_name(language).empty()) {
      language = XLanguage::kEnglish;
    }
    award->name = xe::to_utf8(metadata.display_name(language));
    award->description = xe::to_utf8(metadata.description(language));
  }
  std::error_code ec;
  std::filesystem::remove(copy, ec);
}

}  // namespace

namespace {

// The awards of an AvatarAwards package on the host.
std::vector<GameAvatarAward> LoadAwardsPackage(
    const std::filesystem::path& path) {
  std::vector<GameAvatarAward> awards;
  std::unique_ptr<vfs::Device> device =
      vfs::XContentContainerDevice::CreateContentDevice("", path);
  if (!device || !device->Initialize()) {
    return awards;
  }
  vfs::Entry* root = device->ResolvePath("");
  if (!root) {
    return awards;
  }
  for (const auto& child : root->children()) {
    if ((child->attributes() & vfs::kFileAttributeDirectory) ||
        !avatar_award::IsAcpName(child->name())) {
      continue;
    }
    std::vector<uint8_t> package;
    if (!ReadWhole(child.get(), &package)) {
      continue;
    }
    GameAvatarAward award;
    if (!avatar_award::ReadAcpAssetId(package.data(), package.size(),
                                      award.asset_id)) {
      continue;
    }
    award.package_name = child->name();
    ReadPackageFiles(package, &award);
    awards.push_back(std::move(award));
  }
  return awards;
}

}  // namespace

std::vector<GameAvatarAward> LoadGameAvatarAwards(
    const std::filesystem::path& game_dir) {
  const std::filesystem::path path = game_dir / "AvatarAwards";
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    return {};
  }
  return LoadAwardsPackage(path);
}

std::vector<GameAvatarAward> LoadPackagedGameAvatarAwards(
    const std::filesystem::path& game_package) {
  std::unique_ptr<vfs::Device> device =
      vfs::XContentContainerDevice::CreateContentDevice("", game_package);
  if (!device || !device->Initialize()) {
    return {};
  }
  vfs::Entry* entry = device->ResolvePath("AvatarAwards");
  std::vector<uint8_t> data;
  if (!entry || (entry->attributes() & vfs::kFileAttributeDirectory) ||
      !ReadWhole(entry, &data)) {
    return {};
  }
  device.reset();
  // Like the .acp inside it, the package is opened from a host file.
  static const uint32_t tag = std::random_device()();
  static std::atomic<uint32_t> serial = 0;
  const std::filesystem::path copy =
      std::filesystem::temp_directory_path() /
      fmt::format("xenia-avatar-awards-{:08X}-{}", tag, serial.fetch_add(1));
  std::vector<GameAvatarAward> awards;
  {
    std::ofstream out(copy, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), data.size());
    out.close();
    if (out.good()) {
      awards = LoadAwardsPackage(copy);
    }
  }
  std::error_code ec;
  std::filesystem::remove(copy, ec);
  return awards;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe
