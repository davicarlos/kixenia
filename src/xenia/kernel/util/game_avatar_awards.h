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

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_GAME_AVATAR_AWARDS_H_
