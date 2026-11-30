/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_XAM_USER_PROFILE_H_
#define XENIA_KERNEL_XAM_USER_PROFILE_H_

#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "xenia/kernel/util/avatar_asset_enum.h"
#include "xenia/kernel/util/avatar_award.h"
#include "xenia/kernel/xam/user_property.h"
#include "xenia/kernel/xam/xam.h"
#include "xenia/kernel/xam/xdbf/gpd_info_profile.h"
#include "xenia/kernel/xam/xdbf/gpd_info_title.h"
#include "xenia/kernel/xam/xdbf/xdbf_io.h"

namespace xe {
namespace kernel {
namespace xam {

enum class X_USER_PROFILE_SETTING_SOURCE : uint32_t {
  NO_VALUE = 0,
  DEFAULT = 1,  // Default value taken from default OS values.
  TITLE = 2,    // Value written by title or OS.
  PERMISSION_DENIED = 3,
};

struct X_USER_PROFILE_SETTING {
  xe::be<X_USER_PROFILE_SETTING_SOURCE> source;
  union {
    xe::be<uint32_t> user_index;
    xe::be<uint64_t> xuid;
  };
  xe::be<uint32_t> setting_id;
  union {
    uint8_t data_bytes[sizeof(X_USER_DATA)];
    X_USER_DATA data;
  };
};
static_assert_size(X_USER_PROFILE_SETTING, 40);

enum class X_USER_PROFILE_GAMERCARD_ZONE_OPTIONS {
  GAMERCARD_ZONE_NONE,
  GAMERCARD_ZONE_RR,
  GAMERCARD_ZONE_PRO,
  GAMERCARD_ZONE_FAMILY,
  GAMERCARD_ZONE_UNDERGROUND
};

enum class XTileType {
  kAchievement,
  kGameIcon,
  kGamerTile,
  kGamerTileSmall,
  kLocalGamerTile,
  kLocalGamerTileSmall,
  kBkgnd,
  kAwardedGamerTile,
  kAwardedGamerTileSmall,
  kGamerTileByImageId,
  kPersonalGamerTile,
  kPersonalGamerTileSmall,
  kGamerTileByKey,
  kAvatarGamerTile,
  kAvatarGamerTileSmall,
  kAvatarFullBody
};

// TODO: find filenames of other tile types that are stored in profile
inline const std::map<XTileType, std::string> kTileFileNames = {
    {XTileType::kGamerTile, "tile_64.png"},
    {XTileType::kGamerTileSmall, "tile_32.png"},
    {XTileType::kLocalGamerTile, "tile_64.png"},
    {XTileType::kLocalGamerTileSmall, "tile_32.png"},
    {XTileType::kAwardedGamerTile, "64_{:08x}{:08x}{:08x}.png"},
    {XTileType::kAwardedGamerTileSmall, "32_{:08x}{:08x}{:08x}.png"},
    {XTileType::kGamerTileByImageId, "{:d}_{:08x}{:08x}{:08x}.png"},
    {XTileType::kPersonalGamerTile, "pp_64.png"},
    {XTileType::kPersonalGamerTileSmall, "pp_32.png"},
    {XTileType::kAvatarGamerTile, "avtr_64.png"},
    {XTileType::kAvatarGamerTileSmall, "avtr_32.png"},
};

static constexpr std::pair<uint16_t, uint16_t> kProfileIconSize = {64, 64};
static constexpr std::pair<uint16_t, uint16_t> kProfileIconSizeSmall = {32, 32};

enum class SignInState : uint32_t {
  NotSignedIn,
  SignedInLocally,  // Offline
  SignedInToLive,   // Online
};

class UserProfile {
 public:
  UserProfile(const uint64_t xuid, const X_XAMACCOUNTINFO* account_info);

  uint64_t xuid() const { return xuid_; }
  uint64_t GetOnlineXUID() const {
    return IsLiveEnabled() ? static_cast<uint64_t>(account_info_.xuid_online)
                           : 0;
  }
  // Titles know a user signed in to Live by the online XUID.
  uint64_t GetLogonXUID() const {
    return signin_state() == static_cast<uint32_t>(SignInState::SignedInToLive)
               ? GetOnlineXUID()
               : xuid_;
  }

  std::string name() const { return account_info_.GetGamertagString(); }
  // With no Live service to sign in to, a Live-enabled profile counts as
  // signed in to Live.
  uint32_t signin_state() const {
    return static_cast<uint32_t>(IsLiveEnabled()
                                     ? SignInState::SignedInToLive
                                     : SignInState::SignedInLocally);
  };

  uint32_t GetReservedFlags() const {
    return account_info_.GetReservedFlags();
  };
  uint32_t GetCachedFlags() const { return account_info_.GetCachedFlags(); };
  uint32_t GetCountry() const {
    return static_cast<uint32_t>(account_info_.GetCountry());
  };
  uint32_t GetSubscriptionTier() const {
    return account_info_.GetSubscriptionTier();
  }
  uint32_t GetLanguage() const {
    return static_cast<uint32_t>(account_info_.GetLanguage());
  };

  bool IsParentalControlled() const {
    return account_info_.IsParentalControlled();
  };
  bool IsLiveEnabled() const { return account_info_.IsLiveEnabled(); }

  void ClearProfileIcon(XTileType icon_type) {
    profile_images_.erase(icon_type);
  }

  std::span<const uint8_t> GetProfileIcon(XTileType icon_type) {
    // First check if the requested type exists
    if (profile_images_.find(icon_type) != profile_images_.cend()) {
      return {profile_images_[icon_type].data(),
              profile_images_[icon_type].size()};
    }

    // If personal/local tile requested but not found, fall back to regular tile
    if (icon_type == XTileType::kPersonalGamerTile ||
        icon_type == XTileType::kLocalGamerTile) {
      icon_type = XTileType::kGamerTile;
    } else if (icon_type == XTileType::kPersonalGamerTileSmall ||
               icon_type == XTileType::kLocalGamerTileSmall) {
      icon_type = XTileType::kGamerTileSmall;
    }

    // Try again with the fallback type
    if (!profile_images_.contains(icon_type)) {
      return {};
    }

    return {profile_images_[icon_type].data(),
            profile_images_[icon_type].size()};
  }

  void GetPasscode(uint16_t* passcode) const {
    std::memcpy(passcode, account_info_.passcode,
                sizeof(account_info_.passcode));
  };

  // Public accessor for dashboard GPD (for getting title paths)
  const GpdInfoProfile& dashboard_gpd() const { return dashboard_gpd_; }

  // Public accessor for getting title icon from title GPD
  std::vector<uint8_t> GetTitleIcon(uint32_t title_id) const {
    const GpdInfo* gpd = GetGpd(title_id);
    if (!gpd) {
      return {};
    }
    auto icon_data = gpd->GetImage(kXdbfIdTitle);
    return std::vector<uint8_t>(icon_data.begin(), icon_data.end());
  }

  // Public accessor for getting achievement stats from title GPD
  struct TitleAchievementStats {
    uint32_t achievements_total = 0;
    uint32_t achievements_unlocked = 0;
    uint32_t gamerscore_total = 0;
    uint32_t gamerscore_earned = 0;
  };

  TitleAchievementStats GetTitleAchievementStats(uint32_t title_id) const {
    TitleAchievementStats stats;

    // Get the GPD for this title
    auto it = games_gpd_.find(title_id);
    if (it == games_gpd_.end()) {
      return stats;
    }

    const GpdInfoTitle& title_gpd = it->second;
    if (!title_gpd.IsValid()) {
      return stats;
    }

    stats.achievements_total = title_gpd.GetAchievementCount();
    stats.achievements_unlocked = title_gpd.GetUnlockedAchievementCount();
    stats.gamerscore_total = title_gpd.GetTotalGamerscore();
    stats.gamerscore_earned = title_gpd.GetGamerscore();

    return stats;
  }

  // The profile's avatar manifest (the dashboard's
  // XPROFILE_GAMERCARD_AVATAR_INFO_1 setting), empty when it has none.
  std::vector<uint8_t> GetAvatarManifest() const {
    auto& gpd = const_cast<GpdInfoProfile&>(dashboard_gpd_);
    constexpr uint32_t kAvatarInfo1 = 0x63E80044;
    const auto data = gpd.GetSettingData(kAvatarInfo1);
    return std::vector<uint8_t>(data.begin(), data.end());
  }

  // The title's avatar awards as its GPD records them: how many definitions it
  // has and how many of them are earned (one per body type, as the xam counts
  // them in 0x81921130), and the names of the awards earned, once per award,
  // for display only.
  struct TitleAvatarAwards {
    uint32_t possible = 0;
    uint32_t earned_count = 0;
    std::vector<std::string> earned;
  };

  TitleAvatarAwards GetTitleAvatarAwards(uint32_t title_id) const {
    TitleAvatarAwards awards;
    std::set<uint16_t> named;
    for (const auto& award : GetTitleAvatarAwardList(title_id)) {
      ++awards.possible;
      if (award.earned) {
        ++awards.earned_count;
      }
      if (award.earned && named.insert(award.award_index).second) {
        awards.earned.push_back(xe::to_utf8(award.name));
      }
    }
    return awards;
  }

  // One avatar award definition of a title, as section 6 of its GPD has it.
  struct AvatarAwardView {
    uint64_t key = 0;  // the entry's XDBF key
    uint8_t asset_id[16] = {};
    uint16_t award_index = 0;
    uint8_t body = 0;  // 1 masculine, 2 feminine, 3 both
    uint32_t flags = 0;
    bool earned = false;
    bool secret = false;  // not earned and no 0x8 flag [deduced]
    // FILETIME as the xam's record has it: 0 unless earned online (0x10000).
    uint64_t unlock_time = 0;
    uint32_t image_id = 0;
    std::u16string name, desc, locked_desc;
    std::vector<uint8_t> image;  // only earned ones have it in the GPD
  };

  // Every definition the title's GPD has, in the order xam 17559 enumerates
  // them (last stored first, 0x8192A0F8).
  std::vector<AvatarAwardView> GetTitleAvatarAwardList(
      uint32_t title_id) const {
    std::vector<AvatarAwardView> list;
    auto it = games_gpd_.find(title_id);
    if (it == games_gpd_.end() || !it->second.IsValid()) {
      return list;
    }
    // The getters only read; they aren't const because they hand out
    // pointers into the entries.
    auto& title_gpd = const_cast<GpdInfoTitle&>(it->second);
    namespace award_rules = util::avatar_award;
    for (const uint64_t key :
         award_rules::EnumerationOrder(title_gpd.GetAvatarAwardIds())) {
      const auto* entry = title_gpd.GetAvatarAwardEntry(key);
      if (!entry) {
        continue;
      }
      AvatarAwardView view;
      view.key = key;
      std::memcpy(view.asset_id, entry->asset_id, sizeof(view.asset_id));
      view.award_index = award_rules::AwardIndex(entry->asset_id);
      view.body = award_rules::BodyType(entry->asset_id);
      view.flags = entry->flags;
      view.earned = award_rules::IsEarned(view.flags);
      view.secret = !view.earned && award_rules::IsSecret(view.flags);
      view.unlock_time = view.earned ? award_rules::RecordUnlockTime(
                                            view.flags, entry->unlock_time)
                                      : 0;
      view.image_id = entry->image_id;
      view.name = title_gpd.GetAvatarAwardName(key);
      view.desc = title_gpd.GetAvatarAwardDescription(key);
      view.locked_desc = title_gpd.GetAvatarAwardUnachieved(key);
      const auto image = title_gpd.GetImage(view.image_id);
      view.image.assign(image.begin(), image.end());
      list.push_back(std::move(view));
    }
    return list;
  }

  // One achievement of a title, as its GPD has it. The GPD lists every
  // achievement once the title has run with this profile signed in.
  struct AchievementView {
    uint32_t id = 0;
    uint32_t gamerscore = 0;
    bool earned = false;
    // Not earned, and the title asks to hide it until it is (no 0x8 flag).
    bool secret = false;
    // FILETIME, 0 when unknown or not earned.
    uint64_t unlock_time = 0;
    std::u16string name, desc, locked_desc;
    std::vector<uint8_t> image;  // only earned ones have it in the GPD
  };

  // Every achievement the title's GPD has, in the order they are stored
  // (the title's own order).
  std::vector<AchievementView> GetTitleAchievementList(
      uint32_t title_id) const {
    std::vector<AchievementView> list;
    auto it = games_gpd_.find(title_id);
    if (it == games_gpd_.end() || !it->second.IsValid()) {
      return list;
    }
    auto& title_gpd = const_cast<GpdInfoTitle&>(it->second);
    for (const uint32_t id : title_gpd.GetAchievementsIds()) {
      const auto* entry = title_gpd.GetAchievementEntry(id);
      if (!entry) {
        continue;
      }
      AchievementView view;
      view.id = id;
      view.gamerscore = entry->gamerscore;
      view.earned = entry->is_achievement_unlocked();
      const uint32_t flags = entry->flags;
      view.secret =
          !view.earned &&
          !(flags & static_cast<uint32_t>(AchievementFlags::kShowUnachieved));
      view.unlock_time = view.earned ? uint64_t(entry->unlock_time) : 0;
      view.name = title_gpd.GetAchievementTitle(id);
      view.desc = title_gpd.GetAchievementDescription(id);
      view.locked_desc = title_gpd.GetAchievementUnachievedDescription(id);
      if (view.earned) {
        const auto image = title_gpd.GetImage(entry->image_id);
        view.image.assign(image.begin(), image.end());
      }
      list.push_back(std::move(view));
    }
    return list;
  }

  // For XamUserCreateAvatarAssetEnumerator: the title's section 6 entries,
  // raw, in the order xam 17559 walks them (util::avatar_asset_enum::
  // WalkOrder), an empty one where the list names an entry the section
  // lacks. False when the profile has no GPD for the title.
  bool GetTitleAvatarAwardEntries(
      uint32_t title_id, std::vector<std::vector<uint8_t>>& entries) const {
    entries.clear();
    auto it = games_gpd_.find(title_id);
    if (it == games_gpd_.end() || !it->second.IsValid()) {
      return false;
    }
    const auto& gpd = it->second;
    const uint16_t section = static_cast<uint16_t>(GpdSection::kAvatarAward);
    // The section's list of {entry id, sync id}: the XDBF sync list, which
    // the xam looks up with its own id (0x81933E60 gives 1).
    std::span<const uint8_t> list;
    uint64_t list_id = 0;
    for (const uint64_t id : {uint64_t(0x100000000), uint64_t(1)}) {
      if (const auto* entry = gpd.GetEntry(section, id)) {
        list = entry->data;
        list_id = id;
        break;
      }
    }
    // The list itself is not an award.
    std::vector<uint64_t> stored = gpd.GetAvatarAwardIds();
    std::erase(stored, uint64_t(1));
    if (list_id) {
      std::erase(stored, list_id);
    }
    for (const uint64_t key :
         util::avatar_asset_enum::WalkOrder(list, stored)) {
      const auto* entry = gpd.GetEntry(section, key);
      entries.push_back(entry ? entry->data : std::vector<uint8_t>());
    }
    return true;
  }

  friend class UserTracker;
  friend class GpdAchievementBackend;
  friend class ProfileManager;

 private:
  uint64_t xuid_;
  X_XAMACCOUNTINFO account_info_;

  GpdInfoProfile dashboard_gpd_;
  std::map<uint32_t, GpdInfoTitle> games_gpd_;
  std::vector<Property> properties_;  // Includes contexts!
  std::mutex prop_mutex;              // 5841089C

  std::map<XTileType, std::vector<uint8_t>> profile_images_;

  GpdInfo* GetGpd(const uint32_t title_id);
  const GpdInfo* GetGpd(const uint32_t title_id) const;

  void LoadProfileGpds();
  void LoadProfileIcon(XTileType tile_type);
  void WriteProfileIcon(XTileType tile_type,
                        std::span<const uint8_t> icon_data);
  std::vector<uint8_t> LoadGpd(const uint32_t title_id);
  bool WriteGpd(const uint32_t title_id);
  bool RemoveGpd(const uint32_t title_id);
};

}  // namespace xam
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_XAM_USER_PROFILE_H_
