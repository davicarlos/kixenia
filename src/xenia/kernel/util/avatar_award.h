/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_AVATAR_AWARD_H_
#define XENIA_KERNEL_UTIL_AVATAR_AWARD_H_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>
#include <vector>

namespace xe {
namespace kernel {
namespace util {

// Avatar awards as xam 17559 keeps them: an award is one or more XGAA
// definitions in the title's SPA (one per body type), each written as its own
// entry in section 6 of the title's GPD.
namespace avatar_award {

// The asset id: part mask (bytes 0..3), award index (u16 at 4..5), body type
// in the low nibble of byte 7 (1 masculine, 2 feminine, 3 both) and the
// title id in bytes 12..15.
inline uint16_t AwardIndex(const uint8_t* asset_id) {
  return uint16_t((asset_id[4] << 8) | asset_id[5]);
}

inline uint8_t BodyType(const uint8_t* asset_id) { return asset_id[7] & 0xF; }

inline uint32_t AssetTitleId(const uint8_t* asset_id) {
  return (uint32_t(asset_id[12]) << 24) | (uint32_t(asset_id[13]) << 16) |
         (uint32_t(asset_id[14]) << 8) | uint32_t(asset_id[15]);
}

// The XDBF key of a definition's entry in section 6: vfunc+8 of the XGAA
// vtable 0x816302EC (0x81927A80), used by the award in 0x8192A3D8-0x8192A3F4.
// It takes the title id from the asset id itself (bytes 12..15).
inline uint64_t GpdKey(const uint8_t* asset_id) {
  return (uint64_t(AssetTitleId(asset_id)) << 32) |
         (uint64_t(AwardIndex(asset_id)) << 16) |
         (uint64_t(BodyType(asset_id)) << 8);
}

// Kixenia once keyed section 6 by the XGAA's u32 at raw+24 (the image id), so
// those keys have nothing in the high 32 bits. The sync entries
// (0x100000000, 0x200000000) never look like that.
inline bool IsLegacyGpdKey(uint64_t key) { return (key >> 32) == 0; }

// The key a legacy entry moves to, read from the asset id the entry holds;
// none when the key is already the xam's one.
inline std::optional<uint64_t> MigratedGpdKey(uint64_t key,
                                              const uint8_t* asset_id) {
  if (!IsLegacyGpdKey(key)) {
    return std::nullopt;
  }
  return GpdKey(asset_id);
}

constexpr uint32_t kFlagShowUnachieved = 0x8;
constexpr uint32_t kFlagAchievedOnline = 0x10000;
constexpr uint32_t kFlagAchieved = 0x20000;
constexpr uint32_t kFlagNotAchievable = 0x40000;
// Always set with kFlagAchieved by the award (0x8192A4BC, oris 6,11,16).
constexpr uint32_t kFlagAwarded = 0x100000;

inline bool IsEarned(uint32_t flags) { return (flags & kFlagAchieved) != 0; }

// The award skips a definition whose entry has 0x20000 or 0x40000
// (0x8192A454-0x8192A490).
inline bool CanAward(uint32_t flags) {
  return (flags & (kFlagAchieved | kFlagNotAchievable)) == 0;
}

// The flags an awarded entry gets: the definition's flags with 0x120000, and
// 0x10000 more when the xuid is an online one (0x8192A4A8-0x8192A4BC, the
// entry rebuilt from the XGAA by 0x8192D558, which ORs them in).
inline uint32_t AwardedFlags(uint32_t definition_flags, bool online) {
  return definition_flags | kFlagAchieved | kFlagAwarded |
         (online ? kFlagAchievedOnline : 0);
}

// The FILETIME the xam hands out with an award record: the 52-byte record
// (size stored at 0x8192D770) keeps it only when the entry has 0x10000 (earned
// online) and zeroes it otherwise (0x8192D774-0x8192D788).
inline uint64_t RecordUnlockTime(uint32_t flags, uint64_t unlock_time) {
  return (flags & kFlagAchievedOnline) ? unlock_time : 0;
}

// An earned entry whose image isn't in section 2 of the GPD. Earlier Kixenia
// builds stored the image under the XGAA's raw+32, so the entries they earned
// point (once repaired) at an image id the GPD doesn't have.
inline bool NeedsImage(uint32_t flags, bool has_image) {
  return IsEarned(flags) && !has_image;
}

// Hidden until earned, as for achievements: the 0x8 flag shows an award that
// isn't earned yet. [Deduced from XACH; not seen in the award code.]
inline bool IsSecret(uint32_t flags) {
  return (flags & kFlagShowUnachieved) == 0;
}

// The title's counters (all, masculine, feminine). Method 13 of the tracker
// (0x8192D9C0 -> 0x81921130, 0x8192119C-0x819211D0) adds 1 to all for each
// definition written, and 1 to masculine/feminine when the body type has
// bit 0x1/0x2: an award made for two bodies counts twice in all.
struct BodyCounts {
  uint32_t all = 0;
  uint32_t male = 0;
  uint32_t female = 0;

  void Add(uint8_t body_type) {
    ++all;
    if (body_type & 0x1) ++male;
    if (body_type & 0x2) ++female;
  }
};

// The xam enumerates the tracker's list from the last entry to the first
// (index n-1-i, 0x8192A0F8-0x8192A108), skipping the first |start| of that
// order (0x8192A0DC-0x8192A0E8).
template <typename T>
std::vector<T> EnumerationOrder(const std::vector<T>& stored,
                                size_t start = 0) {
  std::vector<T> order;
  for (size_t i = start; i < stored.size(); ++i) {
    order.push_back(stored[stored.size() - 1 - i]);
  }
  return order;
}

// An award package (.acp) inside the title's AvatarAwards: an XContent
// package whose header names the asset at 0x3E1 (avatar_asset_data.asset_id
// in the metadata).
constexpr size_t kAcpAssetIdOffset = 0x3E1;
constexpr size_t kAcpHeaderMinSize = kAcpAssetIdOffset + 16;

inline bool HasXContentMagic(const uint8_t* data, size_t size) {
  if (size < 4) {
    return false;
  }
  return !std::memcmp(data, "CON ", 4) || !std::memcmp(data, "LIVE", 4) ||
         !std::memcmp(data, "PIRS", 4);
}

// The asset id an .acp's header names; false when it is no package.
inline bool ReadAcpAssetId(const uint8_t* data, size_t size,
                           uint8_t out_id[16]) {
  if (size < kAcpHeaderMinSize || !HasXContentMagic(data, size)) {
    return false;
  }
  std::memcpy(out_id, data + kAcpAssetIdOffset, 16);
  return true;
}

inline bool EqualsNoCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x = char(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z') y = char(y - 'A' + 'a');
    if (x != y) {
      return false;
    }
  }
  return true;
}

inline bool IsAcpName(std::string_view name) {
  return name.size() > 4 && EqualsNoCase(name.substr(name.size() - 4), ".acp");
}

// The award's icon inside its .acp, whatever the case of its name.
inline bool IsAcpIconName(std::string_view name) {
  return EqualsNoCase(name, "icon.png");
}

// XamAvatarWearNow's handler (xam 17559, 0x81982890) reads the dashboard's
// avatar setting and fails with 0x80990001 unless it is 1000 bytes, which a
// profile with no avatar stored isn't either (0x819824B4).
constexpr size_t kManifestBytes = 1000;
constexpr uint32_t kManifestSizeError = 0x80990001;
// Before writing it back it records the wearer's offline xuid at +0x380 and
// zeroes the 5 bytes at +0x388 (0x819827A4).
constexpr size_t kManifestWearerXuid = 0x380;
constexpr size_t kManifestWearerTail = 0x388;
inline void StampWearer(uint8_t* manifest, uint64_t offline_xuid) {
  for (int i = 0; i < 8; ++i) {
    manifest[kManifestWearerXuid + i] = uint8_t(offline_xuid >> (56 - 8 * i));
  }
  std::memset(manifest + kManifestWearerTail, 0, 5);
}
// XamAvatarWearNow's notification in the avatar editor (0x81674F14).
constexpr uint32_t kWearNowNotification = 0x80050018;

}  // namespace avatar_award

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_AVATAR_AWARD_H_
