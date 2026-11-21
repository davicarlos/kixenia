/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_VFS_SVOD_WALK_H_
#define XENIA_VFS_SVOD_WALK_H_

#include <cstdint>

namespace xe {
namespace vfs {

// The block numbers of an SVOD's directory tree come from the image. The
// device took block - start_data_block * 2 without comparing them, so a block
// under the start wrapped around to a file index no fragment has, and the
// lookup of that fragment threw (nothing catches it, and the host ended).

// The block's position counted from the first data block, or false when the
// block is before it. EGDF layouts are two blocks (0x1000 bytes) later, which
// is added to the block rather than to the difference: the difference may be
// below zero when the sum is not.
inline bool SvodTrueBlock(uint64_t block, uint64_t start_data_block,
                          bool enhanced_gdf, uint64_t* true_block) {
  const uint64_t base = start_data_block * 2;
  const uint64_t shifted = enhanced_gdf ? block + 2 : block;
  if (shifted < base) {
    return false;
  }
  *true_block = shifted - base;
  return true;
}

}  // namespace vfs
}  // namespace xe

#endif  // XENIA_VFS_SVOD_WALK_H_
