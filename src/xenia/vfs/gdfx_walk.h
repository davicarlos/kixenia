/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_VFS_GDFX_WALK_H_
#define XENIA_VFS_GDFX_WALK_H_

#include <cstddef>
#include <cstdint>

namespace xe {
namespace vfs {

// Limits for reading a GDFX directory tree out of a disc image. The tree is
// read from the image, which can be damaged or made on purpose: an entry that
// points back at itself, or at an ancestor, or at a directory that is itself,
// made the recursion that reads it run until the host's stack was gone, and the
// offsets of the entries were never compared to the directory's size.

// How deep the recursion may go. A balanced tree is a few tens deep; the limit
// is above what a lopsided one of a real disc would need (the lookup in
// gdfx_util.h stops at 100) and far under what a frame of the recursion costs
// the stack.
constexpr int kGdfxMaxWalkDepth = 1000;

// Bytes of an entry before its name.
constexpr size_t kGdfxEntryHeaderSize = 14;

// Whether the entry |entry_ordinal| (a position in words of 4 bytes) has its
// 14 byte header inside a directory of |dir_size| bytes.
inline bool GdfxEntryHeaderFits(uint32_t entry_ordinal, size_t dir_size) {
  const uint64_t offset = uint64_t(entry_ordinal) * 4;
  return offset + kGdfxEntryHeaderSize <= dir_size;
}

// Whether the name of that entry, |name_length| bytes after the header, is too.
inline bool GdfxEntryNameFits(uint32_t entry_ordinal, uint8_t name_length,
                              size_t dir_size) {
  const uint64_t offset = uint64_t(entry_ordinal) * 4;
  return offset + kGdfxEntryHeaderSize + name_length <= dir_size;
}

// Whether a directory or file of |length| bytes at |sector| lies inside an image
// of |image_size| bytes. The old check only compared where it starts, and with
// <, so a start at 0 to 13 bytes from the end passed and the read after it went
// past.
inline bool GdfxExtentFits(size_t game_offset, uint32_t sector,
                           uint32_t length, size_t image_size,
                           size_t sector_size) {
  const uint64_t end = uint64_t(game_offset) + uint64_t(sector) * sector_size +
                       uint64_t(length);
  return end <= image_size;
}

}  // namespace vfs
}  // namespace xe

#endif  // XENIA_VFS_GDFX_WALK_H_
