/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/util/game_avatar_awards.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <system_error>

#include "third_party/fmt/include/fmt/format.h"
#include "third_party/tomlplusplus/toml.hpp"
#include "xenia/base/cvar.h"
#include "xenia/base/string.h"
#include "xenia/kernel/util/avatar_award.h"
#include "xenia/vfs/avatar_item_package.h"
#include "xenia/vfs/devices/disc_image_device.h"
#include "xenia/vfs/devices/disc_zarchive_device.h"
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

namespace {

// The AvatarAwards on a mounted game: copied out, since the award package is
// opened from a host file like the .acp inside it.
std::vector<GameAvatarAward> LoadAwardsOnDevice(
    std::unique_ptr<vfs::Device> device) {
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

std::string IdHex(const uint8_t id[16]) {
  std::string hex;
  for (int i = 0; i < 16; ++i) {
    hex += fmt::format("{:02X}", id[i]);
  }
  return hex;
}

bool ParseIdHex(std::string_view hex, uint8_t id[16]) {
  if (hex.size() != 32) {
    return false;
  }
  for (int i = 0; i < 16; ++i) {
    unsigned value = 0;
    for (int k = 0; k < 2; ++k) {
      const char c = hex[i * 2 + k];
      value <<= 4;
      if (c >= '0' && c <= '9') {
        value |= c - '0';
      } else if (c >= 'A' && c <= 'F') {
        value |= c - 'A' + 10;
      } else if (c >= 'a' && c <= 'f') {
        value |= c - 'a' + 10;
      } else {
        return false;
      }
    }
    id[i] = uint8_t(value);
  }
  return true;
}

bool WriteFile(const std::filesystem::path& path,
               const std::vector<uint8_t>& data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(data.data()), data.size());
  out.close();
  return out.good();
}

std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return {};
  }
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

}  // namespace

std::vector<GameAvatarAward> LoadPackagedGameAvatarAwards(
    const std::filesystem::path& game_package) {
  return LoadAwardsOnDevice(
      vfs::XContentContainerDevice::CreateContentDevice("", game_package));
}

std::vector<GameAvatarAward> LoadDiscGameAvatarAwards(
    const std::filesystem::path& image) {
  std::string ext = image.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
  if (ext == ".zar") {
    return LoadAwardsOnDevice(
        std::make_unique<vfs::DiscZarchiveDevice>("", image));
  }
  return LoadAwardsOnDevice(std::make_unique<vfs::DiscImageDevice>("", image));
}

std::vector<GameAvatarAward> LoadAvatarAwardsOfGame(
    const std::filesystem::path& game_path) {
  std::string ext = game_path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
  if (ext == ".xex") {
    return LoadGameAvatarAwards(game_path.parent_path());
  }
  if (ext == ".iso" || ext == ".zar") {
    return LoadDiscGameAvatarAwards(game_path);
  }
  if (ext == ".xbe") {
    return {};
  }
  return LoadPackagedGameAvatarAwards(game_path);
}

bool SaveAvatarAwardsRecord(const std::filesystem::path& dir,
                            const std::vector<GameAvatarAward>& awards) {
  // Written next to the record and swapped in, so a reader sees the old one
  // or the new one whole.
  std::error_code ec;
  const std::filesystem::path work = dir.string() + ".new";
  std::filesystem::remove_all(work, ec);
  std::filesystem::create_directories(work, ec);
  if (ec) {
    return false;
  }
  toml::array list;
  for (const auto& award : awards) {
    const std::string id = IdHex(award.asset_id);
    if ((!award.icon_png.empty() &&
         !WriteFile(work / (id + ".png"), award.icon_png)) ||
        (!award.strb.empty() &&
         !WriteFile(work / (id + ".strb"), award.strb))) {
      std::filesystem::remove_all(work, ec);
      return false;
    }
    toml::table t;
    t.insert("id", id);
    t.insert("package", award.package_name);
    t.insert("name", award.name);
    t.insert("description", award.description);
    list.push_back(std::move(t));
  }
  toml::table index;
  index.insert("count", int64_t(awards.size()));
  index.insert("award", std::move(list));
  {
    std::ofstream out(work / "index.toml", std::ios::trunc);
    out << index;
    out.close();
    if (!out.good()) {
      std::filesystem::remove_all(work, ec);
      return false;
    }
  }
  std::filesystem::remove_all(dir, ec);
  std::filesystem::rename(work, dir, ec);
  return !ec;
}

std::optional<std::vector<GameAvatarAward>> LoadAvatarAwardsRecord(
    const std::filesystem::path& dir) {
  const std::filesystem::path index_path = dir / "index.toml";
  std::error_code ec;
  if (!std::filesystem::is_regular_file(index_path, ec)) {
    return std::nullopt;
  }
  toml::table index;
  try {
    index = toml::parse_file(index_path.string());
  } catch (const toml::parse_error&) {
    return std::nullopt;
  }
  std::vector<GameAvatarAward> awards;
  if (const auto* list = index["award"].as_array()) {
    for (const auto& node : *list) {
      const auto* t = node.as_table();
      if (!t) {
        continue;
      }
      GameAvatarAward award;
      const std::string id = (*t)["id"].value_or(std::string());
      if (!ParseIdHex(id, award.asset_id)) {
        continue;
      }
      award.package_name = (*t)["package"].value_or(std::string());
      award.name = (*t)["name"].value_or(std::string());
      award.description = (*t)["description"].value_or(std::string());
      award.icon_png = ReadFile(dir / (id + ".png"));
      awards.push_back(std::move(award));
    }
  }
  return awards;
}

std::vector<uint8_t> LoadAvatarAwardStrb(const std::filesystem::path& dir,
                                         const uint8_t asset_id[16]) {
  return ReadFile(dir / (IdHex(asset_id) + ".strb"));
}

}  // namespace util
}  // namespace kernel
}  // namespace xe
