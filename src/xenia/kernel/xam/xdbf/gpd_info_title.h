/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2025 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_XAM_XDBF_GPD_INFO_TITLE_H_
#define XENIA_KERNEL_XAM_XDBF_GPD_INFO_TITLE_H_

#include "xenia/kernel/xam/achievement_manager.h"
#include "xenia/kernel/xam/xdbf/gpd_info.h"
#include "xenia/kernel/xam/xdbf/xdbf_io.h"

#include <string>
#include <vector>

#include "xenia/base/memory.h"
#include "xenia/base/string_util.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {
namespace xam {

class GpdInfoTitle : public GpdInfo {
 public:
  GpdInfoTitle() : GpdInfo(-1) {};
  GpdInfoTitle(const uint32_t title_id) : GpdInfo(title_id) {};
  GpdInfoTitle(const uint32_t title_id, const std::vector<uint8_t> buffer)
      : GpdInfo(title_id, buffer) {};

  ~GpdInfoTitle() = default;

  std::vector<uint32_t> GetAchievementsIds() const;

  void AddAchievement(const AchievementDetails* header);

  X_XDBF_GPD_ACHIEVEMENT* GetAchievementEntry(const uint32_t id);
  std::u16string GetAchievementTitle(const uint32_t id);
  std::u16string GetAchievementDescription(const uint32_t id);
  std::u16string GetAchievementUnachievedDescription(const uint32_t id);

  // Avatar awards (section 6), one entry per XGAA definition, keyed by
  // util::avatar_award::GpdKey. AddAvatarAward adds an unearned entry for a
  // definition the title has, if there is none yet (and brings the image id
  // and +36 of an existing one up to date); the strings are the award's name
  // and its earned and unearned descriptions.
  void AddAvatarAward(const AvatarAwardTableEntry* award,
                      const std::u16string& name,
                      const std::u16string& description,
                      const std::u16string& unachieved);
  X_XDBF_GPD_AVATAR_AWARD* GetAvatarAwardEntry(const uint64_t key);
  // The keys in the order the entries are stored.
  std::vector<uint64_t> GetAvatarAwardIds() const;
  std::u16string GetAvatarAwardName(const uint64_t key);
  std::u16string GetAvatarAwardDescription(const uint64_t key);
  std::u16string GetAvatarAwardUnachieved(const uint64_t key);
  // Moves the entries older builds keyed by the XGAA's raw+24 to the xam's
  // key. Returns how many entries changed.
  uint32_t MigrateAvatarAwardKeys();

  uint32_t GetTotalGamerscore() const;
  uint32_t GetGamerscore() const;
  uint32_t GetAchievementCount() const;
  uint32_t GetUnlockedAchievementCount() const;

 private:
  std::u16string GetAchievementString(const uint32_t id, uint32_t index);
  std::u16string GetEntryString(GpdSection section, size_t header_size,
                                const uint64_t id, uint32_t index);
};

}  // namespace xam
}  // namespace kernel
}  // namespace xe
#endif  // XENIA_KERNEL_XAM_XDBF_GPD_INFO_TITLE_H_
