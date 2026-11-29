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
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <span>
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

// Some packages carry UTF-8 text that was read as Windows-1252 and stored
// again as UTF-16 ("whoâ€™s" for "who’s", Kinect Joy Ride's awards). Undoes
// that when every character maps back to one byte and the bytes are UTF-8
// with at least one multibyte sequence; anything else is kept as it is.
std::string RepairDoubleEncoding(const std::string& text) {
  static const char16_t kCp1252High[32] = {
      0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
      0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
      0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};
  // Every lead byte read as Windows-1252 is a character from U+00C2 to
  // U+00F4, which UTF-8 writes as C3 xx.
  if (text.find('\xC3') == std::string::npos) {
    return text;
  }
  const std::u16string wide = xe::to_utf16(text);
  std::string bytes;
  bytes.reserve(wide.size());
  for (const char16_t c : wide) {
    if (c < 0x80 || (c >= 0xA0 && c <= 0xFF)) {
      bytes.push_back(char(c));
      continue;
    }
    const auto* hit = std::find(std::begin(kCp1252High),
                                std::end(kCp1252High), c);
    if (c == 0 || hit == std::end(kCp1252High)) {
      return text;
    }
    bytes.push_back(char(0x80 + (hit - std::begin(kCp1252High))));
  }
  // Valid UTF-8, with a multibyte sequence somewhere.
  bool multibyte = false;
  for (size_t i = 0; i < bytes.size();) {
    const uint8_t lead = uint8_t(bytes[i]);
    if (lead < 0x80) {
      ++i;
      continue;
    }
    const size_t n = (lead & 0xE0) == 0xC0   ? 1
                     : (lead & 0xF0) == 0xE0 ? 2
                     : (lead & 0xF8) == 0xF0 ? 3
                                             : 0;
    if (!n || lead < 0xC2 || i + n >= bytes.size()) {
      return text;
    }
    for (size_t k = 1; k <= n; ++k) {
      if ((uint8_t(bytes[i + k]) & 0xC0) != 0x80) {
        return text;
      }
    }
    multibyte = true;
    i += n + 1;
  }
  return multibyte ? bytes : text;
}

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
    award->name =
        RepairDoubleEncoding(xe::to_utf8(metadata.display_name(language)));
    award->description =
        RepairDoubleEncoding(xe::to_utf8(metadata.description(language)));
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
      // Records from before the repair keep the text as the package had it.
      award.name = RepairDoubleEncoding((*t)["name"].value_or(std::string()));
      award.description =
          RepairDoubleEncoding((*t)["description"].value_or(std::string()));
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

namespace {

constexpr size_t kThemeMinSize = 0x10000;
constexpr size_t kThemeMaxSize = 64 * 1024 * 1024;
constexpr int kThemeSearchDepth = 4;
// Enough for any game's folder; past it the search stops.
constexpr size_t kThemeSearchMaxFiles = 20000;

// A content package header: the magic and the content type (0x344).
bool IsThemeHeader(const uint8_t* data, size_t size) {
  if (size < 0x348) {
    return false;
  }
  const bool magic = !std::memcmp(data, "CON ", 4) ||
                     !std::memcmp(data, "LIVE", 4) ||
                     !std::memcmp(data, "PIRS", 4);
  return magic && xe::load_and_swap<uint32_t>(data + 0x344) ==
                      uint32_t(XContentType::kTheme);
}

bool ReadHead(vfs::Entry* entry, uint8_t* out, size_t size) {
  vfs::File* file = nullptr;
  if (entry->Open(vfs::FileAccess::kFileReadData, &file) != X_STATUS_SUCCESS) {
    return false;
  }
  size_t read = 0;
  const X_STATUS status = file->ReadSync(std::span<uint8_t>(out, size), 0,
                                         &read);
  file->Destroy();
  return status == X_STATUS_SUCCESS && read == size;
}

// Inside a disc or a package only the files at the top and the ones that say
// they are a theme, by their name or a folder's, are opened: reading the
// header of every file there (thousands, through the package's blocks) takes
// minutes. The games seen ship them as media/Theme/PUH_Theme,
// media/theme/shapeuplaytheme and nxeart (The King of Fighters XIII, at the
// top of the disc).
bool NamedLikeTheme(std::string_view path) {
  constexpr std::string_view kWord = "theme";
  for (size_t i = 0; i + kWord.size() <= path.size(); ++i) {
    if (avatar_award::EqualsNoCase(path.substr(i, kWord.size()), kWord)) {
      return true;
    }
  }
  return false;
}

bool StartsWithNoCase(std::string_view name, std::string_view prefix) {
  return name.size() >= prefix.size() &&
         avatar_award::EqualsNoCase(name.substr(0, prefix.size()), prefix);
}

void FindThemesOnDevice(vfs::Entry* dir, const std::string& prefix, int depth,
                        size_t* files, std::vector<GameTheme>* out) {
  for (const auto& child : dir->children()) {
    if (*files >= kThemeSearchMaxFiles) {
      return;
    }
    const std::string path = prefix + child->name();
    if (child->attributes() & vfs::kFileAttributeDirectory) {
      if (depth < kThemeSearchDepth) {
        FindThemesOnDevice(child.get(), path + "/", depth + 1, files, out);
      }
      continue;
    }
    ++*files;
    if (child->size() < kThemeMinSize || child->size() > kThemeMaxSize ||
        (depth > 0 && !NamedLikeTheme(path))) {
      continue;
    }
    uint8_t head[0x348];
    if (!ReadHead(child.get(), head, sizeof(head)) ||
        !IsThemeHeader(head, sizeof(head))) {
      continue;
    }
    std::vector<uint8_t> data;
    if (!ReadWhole(child.get(), &data)) {
      continue;
    }
    static const uint32_t tag = std::random_device()();
    static std::atomic<uint32_t> serial = 0;
    const std::filesystem::path copy =
        std::filesystem::temp_directory_path() /
        fmt::format("xenia-theme-{:08X}-{}", tag, serial.fetch_add(1));
    if (WriteFile(copy, data)) {
      if (auto theme = ReadThemePackage(copy)) {
        theme->file = path;
        out->push_back(std::move(*theme));
      }
    }
    std::error_code ec;
    std::filesystem::remove(copy, ec);
  }
}

}  // namespace

bool LooksLikeThemePackage(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  uint8_t head[0x348];
  return in.read(reinterpret_cast<char*>(head), sizeof(head)) &&
         IsThemeHeader(head, sizeof(head));
}

std::optional<GameTheme> ReadThemePackage(const std::filesystem::path& path) {
  if (!LooksLikeThemePackage(path)) {
    return std::nullopt;
  }
  std::unique_ptr<vfs::Device> device =
      vfs::XContentContainerDevice::CreateContentDevice("", path);
  if (!device || !device->Initialize()) {
    return std::nullopt;
  }
  vfs::Entry* root = device->ResolvePath("");
  if (!root) {
    return std::nullopt;
  }
  // Wallpaper1, Wallpaper2...: in their order. A game's art has nxebg.
  std::vector<std::pair<std::string, vfs::Entry*>> files;
  vfs::Entry* art = nullptr;
  for (const auto& child : root->children()) {
    if (child->attributes() & vfs::kFileAttributeDirectory) {
      continue;
    }
    if (StartsWithNoCase(child->name(), "wallpaper")) {
      files.emplace_back(child->name(), child.get());
    } else if (StartsWithNoCase(child->name(), "nxebg")) {
      art = child.get();
    }
  }
  std::sort(files.begin(), files.end());
  GameTheme theme;
  if (files.empty() && art) {
    files.emplace_back(art->name(), art);
    theme.game_art = true;
  }
  for (const auto& [name, entry] : files) {
    std::vector<uint8_t> data;
    if (ReadWhole(entry, &data) && !data.empty()) {
      theme.wallpapers.push_back(std::move(data));
    }
  }
  if (theme.wallpapers.empty()) {
    return std::nullopt;
  }
  if (auto header = vfs::XContentContainerDevice::ReadContainerHeader(path)) {
    const auto& metadata = header->content_metadata;
    XLanguage language = XLanguage(cvars::user_language);
    if (language == XLanguage::kInvalid ||
        language >= XLanguage::kMaxLanguages ||
        metadata.display_name(language).empty()) {
      language = XLanguage::kEnglish;
    }
    theme.name =
        RepairDoubleEncoding(xe::to_utf8(metadata.display_name(language)));
  }
  if (theme.name.empty()) {
    theme.name = path.filename().string();
  }
  return theme;
}

std::vector<GameTheme> LoadThemesOfGame(
    const std::filesystem::path& game_path) {
  std::vector<GameTheme> themes;
  std::string ext = game_path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
  if (ext == ".xbe") {
    return themes;
  }
  if (ext == ".xex") {
    const std::filesystem::path dir = game_path.parent_path();
    std::error_code ec;
    size_t files = 0;
    for (auto it = std::filesystem::recursive_directory_iterator(
             dir, std::filesystem::directory_options::skip_permission_denied,
             ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
      if (it.depth() >= kThemeSearchDepth) {
        it.disable_recursion_pending();
      }
      if (!it->is_regular_file(ec) || ++files > kThemeSearchMaxFiles) {
        if (files > kThemeSearchMaxFiles) {
          break;
        }
        continue;
      }
      // Loose files: every one's header is read, which is quick.
      const auto size = it->file_size(ec);
      if (ec || size < kThemeMinSize || size > kThemeMaxSize) {
        ec.clear();
        continue;
      }
      if (auto theme = ReadThemePackage(it->path())) {
        theme->file =
            std::filesystem::relative(it->path(), dir, ec).generic_string();
        themes.push_back(std::move(*theme));
      }
    }
    return themes;
  }
  std::unique_ptr<vfs::Device> device;
  if (ext == ".iso") {
    device = std::make_unique<vfs::DiscImageDevice>("", game_path);
  } else if (ext == ".zar") {
    device = std::make_unique<vfs::DiscZarchiveDevice>("", game_path);
  } else {
    device = vfs::XContentContainerDevice::CreateContentDevice("", game_path);
  }
  if (!device || !device->Initialize()) {
    return themes;
  }
  if (vfs::Entry* root = device->ResolvePath("")) {
    size_t files = 0;
    FindThemesOnDevice(root, "", 0, &files, &themes);
  }
  return themes;
}

bool SaveThemesRecord(const std::filesystem::path& dir,
                      const std::vector<GameTheme>& themes) {
  std::error_code ec;
  const std::filesystem::path work = dir.string() + ".new";
  std::filesystem::remove_all(work, ec);
  std::filesystem::create_directories(work, ec);
  if (ec) {
    return false;
  }
  toml::array list;
  for (size_t t = 0; t < themes.size(); ++t) {
    toml::array wallpapers;
    for (size_t w = 0; w < themes[t].wallpapers.size(); ++w) {
      const std::string name = fmt::format("{}_{}.jpg", t, w + 1);
      if (!WriteFile(work / name, themes[t].wallpapers[w])) {
        std::filesystem::remove_all(work, ec);
        return false;
      }
      wallpapers.push_back(name);
    }
    toml::table entry;
    if (themes[t].game_art) {
      entry.insert("game_art", true);
    }
    entry.insert("name", themes[t].name);
    entry.insert("file", themes[t].file);
    entry.insert("wallpapers", std::move(wallpapers));
    list.push_back(std::move(entry));
  }
  toml::table index;
  index.insert("count", int64_t(themes.size()));
  index.insert("theme", std::move(list));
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

std::optional<std::vector<RecordedTheme>> LoadThemesRecord(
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
  std::vector<RecordedTheme> themes;
  if (const auto* list = index["theme"].as_array()) {
    for (const auto& node : *list) {
      const auto* t = node.as_table();
      if (!t) {
        continue;
      }
      RecordedTheme theme;
      theme.name = (*t)["name"].value_or(std::string());
      theme.game_art = (*t)["game_art"].value_or(false);
      if (const auto* wallpapers = (*t)["wallpapers"].as_array()) {
        for (const auto& w : *wallpapers) {
          if (auto name = w.value<std::string>()) {
            theme.wallpapers.push_back(dir / *name);
          }
        }
      }
      if (!theme.wallpapers.empty()) {
        themes.push_back(std::move(theme));
      }
    }
  }
  return themes;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe
