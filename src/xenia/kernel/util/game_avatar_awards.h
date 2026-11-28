/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_GAME_AVATAR_AWARDS_H_
#define XENIA_KERNEL_UTIL_GAME_AVATAR_AWARDS_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace xe {
namespace kernel {
namespace util {

// One award package (.acp) of a title's AvatarAwards: the asset id its header
// names (0x3E1), the icon.png inside it and the asset's STRB, which is what
// an installed avatar item holds (vfs/avatar_item_package.h). The header's thumbnail and texts
// aren't used: some packages have no thumbnail, and the texts come from the
// GPD/SPA.
struct GameAvatarAward {
  uint8_t asset_id[16] = {};
  std::string package_name;     // the .acp's name in AvatarAwards
  std::vector<uint8_t> icon_png;  // empty when the package has none
  std::vector<uint8_t> strb;      // empty when the package has none
  // The package header's display name and description, in the user's
  // language (user_language), else English. Used when the profile doesn't
  // list the title's awards (never played here).
  std::string name;
  std::string description;
};

// Reads <game_dir>/AvatarAwards (the PIRS package xam 17559 opens as
// '%s\AvatarAwards', 0x81909D30), without the title running. Empty when the
// game has none. Every .acp is read whole, so call it on demand, not while
// scanning a library.
std::vector<GameAvatarAward> LoadGameAvatarAwards(
    const std::filesystem::path& game_dir);

// The same for a game in a package (Games on Demand, Xbox Live Arcade):
// the AvatarAwards inside it.
std::vector<GameAvatarAward> LoadPackagedGameAvatarAwards(
    const std::filesystem::path& game_package);

// The same for a disc image (.iso or .zar): the AvatarAwards on the disc.
std::vector<GameAvatarAward> LoadDiscGameAvatarAwards(
    const std::filesystem::path& image);

// Whichever of the above fits the game's file: a default.xex in a folder,
// a disc image or a package. Empty for an original Xbox game.
std::vector<GameAvatarAward> LoadAvatarAwardsOfGame(
    const std::filesystem::path& game_path);

// The awards a game ships, kept in |dir| (a folder of the library entry) so
// the game isn't opened again: index.toml lists them, and each one's icon and
// STRB are files named after the asset id. A record with no awards says the
// game was looked at and has none. Written whole or not at all.
bool SaveAvatarAwardsRecord(const std::filesystem::path& dir,
                            const std::vector<GameAvatarAward>& awards);
// The record without the STRBs (read them with LoadAvatarAwardStrb), or
// nullopt when the game wasn't looked at yet.
std::optional<std::vector<GameAvatarAward>> LoadAvatarAwardsRecord(
    const std::filesystem::path& dir);
std::vector<uint8_t> LoadAvatarAwardStrb(const std::filesystem::path& dir,
                                         const uint8_t asset_id[16]);

// A dashboard theme (content type 0x00030000): what changes the background
// of the 17559 dashboard. Its package holds Wallpaper1..4 (JPEG, 1280x720)
// and DashStyle. Some games ship one, as a reward, next to their files
// (PowerUp Heroes: media/Theme/PUH_Theme).
//
// A game's own art (nxeart, The King of Fighters XIII) is the same kind of
// package with nxebg.jpg, the background the dashboard shows behind the game
// while it is selected, and nxeslot.jpg: that is |game_art|, and its one
// wallpaper is nxebg.
struct GameTheme {
  std::string name;  // the package header's display name
  std::string file;  // where it was found, relative to the game
  std::vector<std::vector<uint8_t>> wallpapers;
  bool game_art = false;
};

// The theme in a package on the host, nullopt when it isn't a theme.
std::optional<GameTheme> ReadThemePackage(const std::filesystem::path& path);
// True when the file starts like a theme package (a quick look at the
// header, for listing installed content).
bool LooksLikeThemePackage(const std::filesystem::path& path);

// The themes a game ships: looked for in the game's folder, package or disc,
// a few levels down: every file of a folder; on a disc or in a package the
// files at the top and the ones with "theme" in their path.
std::vector<GameTheme> LoadThemesOfGame(const std::filesystem::path& game_path);

// The same record as the awards', for themes: index.toml and the wallpapers
// as <theme>_<n>.jpg. LoadThemesRecord gives the wallpapers' paths instead
// of their bytes.
struct RecordedTheme {
  std::string name;
  std::vector<std::filesystem::path> wallpapers;
  bool game_art = false;
};
bool SaveThemesRecord(const std::filesystem::path& dir,
                      const std::vector<GameTheme>& themes);
std::optional<std::vector<RecordedTheme>> LoadThemesRecord(
    const std::filesystem::path& dir);

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_GAME_AVATAR_AWARDS_H_
