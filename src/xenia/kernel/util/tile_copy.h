/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_TILE_COPY_H_
#define XENIA_KERNEL_UTIL_TILE_COPY_H_

#include <cstddef>
#include <cstdint>
#include <limits>

namespace xe {
namespace kernel {
namespace util {

// What XamReadTile does with a tile (a gamer picture or an achievement icon, a
// PNG of some KiB) and the size the title gave for its buffer. The size is read
// from the same word the size needed is written to, and it was overwritten
// before being looked at: the tile was copied whole over whatever the buffer
// was in, whatever its size.
struct TileCopyPlan {
  // The buffer is big enough (an empty tile is).
  bool fits;
  // Bytes to copy to the buffer.
  uint32_t copy_bytes;
  // What to write to the size word: the size of the tile.
  uint32_t size_out;
};

inline TileCopyPlan PlanTileCopy(size_t tile_size, uint32_t guest_capacity) {
  const uint32_t size_out =
      tile_size > std::numeric_limits<uint32_t>::max()
          ? std::numeric_limits<uint32_t>::max()
          : static_cast<uint32_t>(tile_size);
  if (size_out > guest_capacity) {
    return {false, 0, size_out};
  }
  return {true, size_out, size_out};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_TILE_COPY_H_
