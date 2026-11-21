/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_VFS_STFS_BOUNDS_H_
#define XENIA_VFS_STFS_BOUNDS_H_

#include <cstdint>

namespace xe {
namespace vfs {

// Whether |length| bytes at |offset| are inside a file of |file_size| bytes.
// The offsets of an STFS package's directory, hash tables and data blocks come
// from block numbers in the package, and were used to read the mapped file as
// they were: a truncated package, or a block number that isn't there, read
// past the mapping. offset + length is not compared directly, as it can wrap.
inline bool StfsRangeInside(uint64_t offset, uint64_t length,
                            uint64_t file_size) {
  return offset <= file_size && length <= file_size - offset;
}

}  // namespace vfs
}  // namespace xe

#endif  // XENIA_VFS_STFS_BOUNDS_H_
