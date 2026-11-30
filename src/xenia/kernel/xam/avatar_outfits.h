/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Developers. All rights reserved.                      *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_XAM_AVATAR_OUTFITS_H_
#define XENIA_KERNEL_XAM_AVATAR_OUTFITS_H_

#include <cstdint>
#include <string>
#include <vector>

#include "xenia/kernel/xam/content_manager.h"

namespace xe {
namespace kernel {
namespace xam {
namespace avatar_outfits {

// The outfits the 17559 avatar editor (AvatarEditor.xex, title 0x584D07D1)
// saves: each one a saved game of the editor's (0x920BF270, 0x920BE178), a
// package holding one file named as the package, 0x400 bytes with the
// avatar's 1000-byte manifest in front (state 5 of 0x920BE978). The editor
// lists at most 99 (0x920BDF98, 0x920BDCF0), those whose file name has
// "OUTFIT00_" in it (0x920BDC70).
constexpr uint32_t kMaxOutfits = 99;
constexpr size_t kManifestSize = 1000;

struct Outfit {
  XCONTENT_AGGREGATE_DATA data;
  std::u16string name;
  std::vector<uint8_t> manifest;  // kManifestSize bytes
};

std::vector<Outfit> List(ContentManager* content, uint64_t xuid);

// Saves |manifest| as a new outfit named |name|; false when there are
// already kMaxOutfits or it couldn't be written.
bool Save(ContentManager* content, uint64_t xuid, const std::u16string& name,
          const std::vector<uint8_t>& manifest);

bool Delete(ContentManager* content, uint64_t xuid,
            const XCONTENT_AGGREGATE_DATA& data);

// The number the editor gives the next outfit's default name: one past the
// largest trailing number among the names (0x920BDDA0, 0x920BDA68).
uint32_t NextNumber(const std::vector<Outfit>& outfits);

}  // namespace avatar_outfits
}  // namespace xam
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_XAM_AVATAR_OUTFITS_H_
