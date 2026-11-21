/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_VFS_STFS_PARENT_H_
#define XENIA_VFS_STFS_PARENT_H_

#include <cstddef>
#include <cstdint>

namespace xe {
namespace vfs {

// Where an STFS directory entry's parent is. |directory_index| is read from
// the package: 0xFFFF is the root, any other value is the position of an
// earlier entry in the table. It used to index the list of entries as it was,
// so a damaged or forged package that named a position that wasn't there read
// past the list and put the entry under whatever pointer was found.
struct StfsParent {
  bool valid;
  bool root;
  size_t index;  // Only when valid and not the root.
};

inline StfsParent ResolveStfsParent(uint16_t directory_index,
                                    size_t entries_read) {
  if (directory_index == 0xFFFF) {
    return {true, true, 0};
  }
  if (directory_index >= entries_read) {
    return {false, false, 0};
  }
  return {true, false, directory_index};
}

}  // namespace vfs
}  // namespace xe

#endif  // XENIA_VFS_STFS_PARENT_H_
