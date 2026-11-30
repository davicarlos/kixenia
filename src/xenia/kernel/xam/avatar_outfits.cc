/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Developers. All rights reserved.                      *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/avatar_outfits.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>

#include "third_party/fmt/include/fmt/format.h"
#include "xenia/base/filesystem.h"
#include "xenia/kernel/title_id_utils.h"

namespace xe {
namespace kernel {
namespace xam {
namespace avatar_outfits {

namespace {

constexpr std::string_view kFilePrefix = "OUTFIT00_";
// What the editor writes and reads in the package's file (0x920BED9C,
// 0x920BEF84).
constexpr size_t kFileSize = 0x400;
// XCONTENTDEVICE_TYPE_HDD: where the editor's saves go when it doesn't ask
// (device 0 in XamContentCreateEx).
constexpr uint32_t kHardDrive = 1;

XCONTENT_AGGREGATE_DATA OutfitData(uint64_t xuid) {
  XCONTENT_AGGREGATE_DATA data;
  std::memset(&data, 0, sizeof(data));
  data.device_id = kHardDrive;
  data.content_type = XContentType::kSavedGame;
  data.title_id = kAvatarEditorID;
  data.xuid = xuid;
  return data;
}

std::filesystem::path FilePath(const std::filesystem::path& package,
                               const XCONTENT_AGGREGATE_DATA& data) {
  // "save:\%s" with the package's own file name (0x920060E8).
  return package / xe::to_path(data.file_name());
}

// "OUTFIT00_%02d%02d%02d_%02d%02d%04d" (0x920060FC): the time it's saved,
// with the seconds drawn again while the name is taken (0x920BF270).
std::string NewFileName(const std::vector<Outfit>& outfits, int attempt) {
  const std::time_t now = std::time(nullptr);
  std::tm local = {};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  const int second = attempt ? std::rand() % 60 : local.tm_sec;
  std::string name =
      fmt::format("{}{:02d}{:02d}{:02d}_{:02d}{:02d}{:04d}", kFilePrefix,
                  local.tm_hour, local.tm_min, second, local.tm_mday,
                  local.tm_mon + 1, local.tm_year + 1900);
  for (const auto& outfit : outfits) {
    if (outfit.data.file_name() == name) {
      return {};
    }
  }
  return name;
}

}  // namespace

std::vector<Outfit> List(ContentManager* content, uint64_t xuid) {
  std::vector<Outfit> outfits;
  if (!content) {
    return outfits;
  }
  for (auto data : content->ListContent(kHardDrive, xuid, kAvatarEditorID,
                                        XContentType::kSavedGame)) {
    if (data.file_name().find(kFilePrefix) == std::string::npos) {
      continue;
    }
    std::filesystem::path package;
    if (!content->GetPackageHostPath(xuid, data, &package)) {
      continue;
    }
    auto file = xe::filesystem::OpenFile(FilePath(package, data), "rb");
    if (!file) {
      continue;
    }
    Outfit outfit;
    outfit.manifest.resize(kManifestSize);
    const size_t read = fread(outfit.manifest.data(), 1, kManifestSize, file);
    fclose(file);
    if (read != kManifestSize) {
      continue;
    }
    outfit.name = data.display_name();
    outfit.data = data;
    outfits.push_back(std::move(outfit));
    if (outfits.size() >= kMaxOutfits) {
      break;
    }
  }
  return outfits;
}

bool Save(ContentManager* content, uint64_t xuid, const std::u16string& name,
          const std::vector<uint8_t>& manifest) {
  if (!content || manifest.size() != kManifestSize) {
    return false;
  }
  const auto outfits = List(content, xuid);
  if (outfits.size() >= kMaxOutfits) {
    return false;
  }
  XCONTENT_AGGREGATE_DATA data = OutfitData(xuid);
  data.set_display_name(name);
  std::string file_name;
  for (int attempt = 0; attempt < 10 && file_name.empty(); ++attempt) {
    file_name = NewFileName(outfits, attempt);
  }
  if (file_name.empty()) {
    return false;
  }
  data.set_file_name(file_name);
  if (content->CreatePackage(xuid, data) != X_ERROR_SUCCESS) {
    return false;
  }
  std::filesystem::path package;
  bool written = false;
  if (content->GetPackageHostPath(xuid, data, &package)) {
    std::vector<uint8_t> bytes(kFileSize, 0);
    std::copy(manifest.begin(), manifest.end(), bytes.begin());
    if (auto file = xe::filesystem::OpenFile(FilePath(package, data), "wb")) {
      written = fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
      fclose(file);
    }
  }
  if (!written || content->WriteContentHeaderFile(xuid, data)) {
    content->DeleteContent(xuid, data);
    return false;
  }
  return true;
}

bool Delete(ContentManager* content, uint64_t xuid,
            const XCONTENT_AGGREGATE_DATA& data) {
  if (!content) {
    return false;
  }
  if (content->DeleteContent(xuid, data) != X_ERROR_SUCCESS) {
    return false;
  }
  // The header the listing reads the name from goes too.
  std::filesystem::path package;
  if (content->GetPackageTargetPath(xuid, data, &package)) {
    std::error_code ec;
    std::filesystem::remove(package.parent_path().parent_path() / "Headers" /
                                package.parent_path().filename() /
                                (package.filename().string() + ".header"),
                            ec);
  }
  return true;
}

uint32_t NextNumber(const std::vector<Outfit>& outfits) {
  uint32_t largest = 0;
  for (const auto& outfit : outfits) {
    const std::u16string& name = outfit.name;
    size_t end = name.size();
    size_t begin = end;
    while (begin > 0 && name[begin - 1] >= u'0' && name[begin - 1] <= u'9') {
      --begin;
    }
    if (begin == end || end - begin > 4) {
      continue;
    }
    uint32_t number = 0;
    for (size_t i = begin; i < end; ++i) {
      number = number * 10 + uint32_t(name[i] - u'0');
    }
    largest = std::max(largest, number);
  }
  return largest + 1;
}

}  // namespace avatar_outfits
}  // namespace xam
}  // namespace kernel
}  // namespace xe
