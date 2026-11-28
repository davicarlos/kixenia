/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2024 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/xdbf/gpd_info_title.h"
#include <ranges>

#include "xenia/kernel/util/avatar_award.h"

namespace xe {
namespace kernel {
namespace xam {

X_XDBF_GPD_ACHIEVEMENT* GpdInfoTitle::GetAchievementEntry(const uint32_t id) {
  Entry* entry = GetEntry(static_cast<uint16_t>(GpdSection::kAchievement), id);

  if (!entry) {
    return nullptr;
  }

  return reinterpret_cast<X_XDBF_GPD_ACHIEVEMENT*>(entry->data.data());
}

// The strings sit one after another past the header, each one terminated
std::u16string GpdInfoTitle::GetAchievementString(const uint32_t id,
                                                  uint32_t index) {
  return GetEntryString(GpdSection::kAchievement,
                        sizeof(X_XDBF_GPD_ACHIEVEMENT), id, index);
}

std::u16string GpdInfoTitle::GetEntryString(GpdSection section,
                                            size_t header_size,
                                            const uint64_t id,
                                            uint32_t index) {
  const Entry* entry = GetEntry(static_cast<uint16_t>(section), id);

  if (!entry || entry->data.size() < header_size) {
    return std::u16string();
  }

  std::u16string_view strings(
      reinterpret_cast<const char16_t*>(entry->data.data() + header_size),
      (entry->data.size() - header_size) / sizeof(char16_t));

  for (uint32_t i = 0; i < index; ++i) {
    const size_t terminator = strings.find(u'\0');

    if (terminator == std::u16string_view::npos) {
      return std::u16string();
    }

    strings.remove_prefix(terminator + 1);
  }

  return string_util::read_u16string_and_swap(strings.data(), strings.size());
}

std::u16string GpdInfoTitle::GetAchievementTitle(const uint32_t id) {
  return GetAchievementString(id, 0);
}

std::u16string GpdInfoTitle::GetAchievementDescription(const uint32_t id) {
  return GetAchievementString(id, 1);
}

std::u16string GpdInfoTitle::GetAchievementUnachievedDescription(
    const uint32_t id) {
  return GetAchievementString(id, 2);
}

std::vector<uint32_t> GpdInfoTitle::GetAchievementsIds() const {
  std::vector<uint32_t> ids;

  auto achievements =
      entries_ | std::views::filter([](const auto& entry) {
        return !IsSyncEntry(&entry);
      }) |
      std::views::filter([](const auto& entry) {
        return IsEntryOfSection(&entry, GpdSection::kAchievement);
      });

  for (const auto& achievement : achievements) {
    ids.push_back(static_cast<uint32_t>(achievement.info.id));
  }
  return ids;
}

void GpdInfoTitle::AddAchievement(const AchievementDetails* header) {
  Entry* entry =
      GetEntry(static_cast<uint16_t>(GpdSection::kAchievement), header->id);

  if (entry) {
    return;
  }

  X_XDBF_GPD_ACHIEVEMENT internal_info;
  internal_info.magic = sizeof(X_XDBF_GPD_ACHIEVEMENT);
  internal_info.id = header->id;
  internal_info.image_id = header->image_id;
  internal_info.gamerscore = header->gamerscore;
  internal_info.flags = header->flags;
  internal_info.unlock_time = 0;

  const uint32_t strings_size =
      static_cast<uint32_t>(string_util::size_in_bytes(header->label) +
                            string_util::size_in_bytes(header->description) +
                            string_util::size_in_bytes(header->unachieved));

  const uint32_t entry_size = sizeof(X_XDBF_GPD_ACHIEVEMENT) + strings_size;

  Entry new_entry(header->id, static_cast<uint16_t>(GpdSection::kAchievement),
                  entry_size);

  uint8_t* write_ptr = new_entry.data.data();
  memcpy(write_ptr, &internal_info, sizeof(X_XDBF_GPD_ACHIEVEMENT));

  write_ptr += sizeof(X_XDBF_GPD_ACHIEVEMENT);

  string_util::copy_and_swap_truncating(reinterpret_cast<char16_t*>(write_ptr),
                                        header->label,
                                        header->label.length() + 1);

  write_ptr += string_util::size_in_bytes(header->label);

  string_util::copy_and_swap_truncating(reinterpret_cast<char16_t*>(write_ptr),
                                        header->description,
                                        header->description.length() + 1);

  write_ptr += string_util::size_in_bytes(header->description);

  string_util::copy_and_swap_truncating(reinterpret_cast<char16_t*>(write_ptr),
                                        header->unachieved,
                                        header->unachieved.length() + 1);

  UpsertEntry(&new_entry);
}

void GpdInfoTitle::AddAvatarAward(const AvatarAwardTableEntry* award,
                                  const std::u16string& name,
                                  const std::u16string& description,
                                  const std::u16string& unachieved) {
  const uint64_t key = util::avatar_award::GpdKey(award->asset_id);
  if (auto* existing = GetAvatarAwardEntry(key)) {
    // Older builds wrote the XGAA's raw+32 where the image id goes.
    existing->image_id = award->image_id;
    existing->unk36 = award->unk32;
    return;
  }

  // As 0x8192D558 builds it: size, asset id, image id (vfunc+28), the XGAA's
  // flags, no time yet and raw+32 at +36.
  X_XDBF_GPD_AVATAR_AWARD info = {};
  info.struct_size = sizeof(X_XDBF_GPD_AVATAR_AWARD);
  memcpy(info.asset_id, award->asset_id, sizeof(info.asset_id));
  info.image_id = award->image_id;
  info.flags = award->flags;
  info.unlock_time = 0;
  info.unk36 = award->unk32;

  const uint32_t entry_size = static_cast<uint32_t>(
      sizeof(X_XDBF_GPD_AVATAR_AWARD) + string_util::size_in_bytes(name) +
      string_util::size_in_bytes(description) +
      string_util::size_in_bytes(unachieved));
  Entry new_entry(key, static_cast<uint16_t>(GpdSection::kAvatarAward),
                  entry_size);

  uint8_t* write_ptr = new_entry.data.data();
  memcpy(write_ptr, &info, sizeof(info));
  write_ptr += sizeof(info);
  for (const std::u16string* text : {&name, &description, &unachieved}) {
    string_util::copy_and_swap_truncating(
        reinterpret_cast<char16_t*>(write_ptr), *text, text->length() + 1);
    write_ptr += string_util::size_in_bytes(*text);
  }

  UpsertEntry(&new_entry);
}

X_XDBF_GPD_AVATAR_AWARD* GpdInfoTitle::GetAvatarAwardEntry(const uint64_t key) {
  Entry* entry =
      GetEntry(static_cast<uint16_t>(GpdSection::kAvatarAward), key);
  if (!entry || entry->data.size() < sizeof(X_XDBF_GPD_AVATAR_AWARD)) {
    return nullptr;
  }
  return reinterpret_cast<X_XDBF_GPD_AVATAR_AWARD*>(entry->data.data());
}

std::vector<uint64_t> GpdInfoTitle::GetAvatarAwardIds() const {
  std::vector<uint64_t> ids;
  for (const auto& entry : entries_) {
    if (!IsSyncEntry(&entry) &&
        IsEntryOfSection(&entry, GpdSection::kAvatarAward)) {
      ids.push_back(entry.info.id);
    }
  }
  return ids;
}

std::u16string GpdInfoTitle::GetAvatarAwardName(const uint64_t key) {
  return GetEntryString(GpdSection::kAvatarAward,
                        sizeof(X_XDBF_GPD_AVATAR_AWARD), key, 0);
}

std::u16string GpdInfoTitle::GetAvatarAwardDescription(const uint64_t key) {
  return GetEntryString(GpdSection::kAvatarAward,
                        sizeof(X_XDBF_GPD_AVATAR_AWARD), key, 1);
}

std::u16string GpdInfoTitle::GetAvatarAwardUnachieved(const uint64_t key) {
  return GetEntryString(GpdSection::kAvatarAward,
                        sizeof(X_XDBF_GPD_AVATAR_AWARD), key, 2);
}

uint32_t GpdInfoTitle::MigrateAvatarAwardKeys() {
  // Collected first: moving an entry changes entries_.
  std::vector<Entry> legacy;
  for (const auto& entry : entries_) {
    if (IsSyncEntry(&entry) ||
        !IsEntryOfSection(&entry, GpdSection::kAvatarAward) ||
        entry.data.size() < sizeof(X_XDBF_GPD_AVATAR_AWARD) ||
        !util::avatar_award::IsLegacyGpdKey(entry.info.id)) {
      continue;
    }
    legacy.push_back(entry);
  }

  uint32_t moved = 0;
  for (Entry& old_entry : legacy) {
    const auto* award =
        reinterpret_cast<const X_XDBF_GPD_AVATAR_AWARD*>(old_entry.data.data());
    const auto key =
        util::avatar_award::MigratedGpdKey(old_entry.info.id, award->asset_id);
    if (!key) {
      continue;
    }
    const uint32_t flags = award->flags;
    if (Entry* current = GetEntry(old_entry.info.section, old_entry.info.id)) {
      DeleteEntry(current);
    }
    ++moved;
    // Two legacy entries for one definition: keep the earned one.
    if (const auto* other = GetAvatarAwardEntry(*key)) {
      if (other->is_earned() || !util::avatar_award::IsEarned(flags)) {
        continue;
      }
    }
    Entry new_entry(*key, static_cast<uint16_t>(GpdSection::kAvatarAward),
                    static_cast<uint32_t>(old_entry.data.size()));
    memcpy(new_entry.data.data(), old_entry.data.data(),
           old_entry.data.size());
    UpsertEntry(&new_entry);
  }
  return moved;
}

uint32_t GpdInfoTitle::GetTotalGamerscore() const {
  const auto ids = GetAchievementsIds();

  uint32_t gamerscore = 0;
  for (const auto id : ids) {
    gamerscore +=
        const_cast<GpdInfoTitle*>(this)->GetAchievementEntry(id)->gamerscore;
  }

  return gamerscore;
}
uint32_t GpdInfoTitle::GetGamerscore() const {
  const auto ids = GetAchievementsIds();
  uint32_t gamerscore = 0;
  for (const auto id : ids) {
    const auto entry = const_cast<GpdInfoTitle*>(this)->GetAchievementEntry(id);
    if (entry->is_achievement_unlocked()) {
      gamerscore += entry->gamerscore;
    }
  }
  return gamerscore;
}

uint32_t GpdInfoTitle::GetAchievementCount() const {
  return static_cast<uint32_t>(GetAchievementsIds().size());
}

uint32_t GpdInfoTitle::GetUnlockedAchievementCount() const {
  const auto ids = GetAchievementsIds();
  uint32_t count = 0;
  for (const auto id : ids) {
    const auto entry = const_cast<GpdInfoTitle*>(this)->GetAchievementEntry(id);
    if (entry->is_achievement_unlocked()) {
      count += 1;
    }
  }
  return count;
}

}  // namespace xam
}  // namespace kernel
}  // namespace xe
