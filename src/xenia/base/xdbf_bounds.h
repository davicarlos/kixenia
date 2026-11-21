/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_BASE_XDBF_BOUNDS_H_
#define XENIA_BASE_XDBF_BOUNDS_H_

#include <cstddef>
#include <cstdint>

namespace xe {

// Bounds checks for an XDBF in memory (a game's resource, or a profile's GPD
// file): a header, then a table of entries, then a table of free spans, then
// the data the entries point at. The counts and offsets are read from the file,
// which can be truncated or damaged, and were used as they were: the tables
// were placed by adding counts to the start of the buffer without looking at
// its size, and an entry with a forged offset or size was copied from past the
// end of it, with a vector of up to 4 GiB allocated for it. All of the
// arithmetic here is in 64 bits, so a count of 0xFFFFFFFF doesn't wrap.

// Whether the header's counts describe tables that fit in a buffer of
// |buffer_size| bytes, and the number of used slots doesn't exceed the
// number of slots. On success |data_start| is where the data starts: the offset
// of the entries are relative to it.
inline bool XdbfTablesFit(uint64_t buffer_size, uint64_t header_size,
                          uint64_t entry_size, uint64_t free_loc_size,
                          uint32_t entry_count, uint32_t entry_used,
                          uint32_t free_count, uint32_t free_used,
                          uint64_t* data_start) {
  if (entry_used > entry_count || free_used > free_count) {
    return false;
  }
  const uint64_t entry_table = uint64_t(entry_count) * entry_size;
  const uint64_t free_table = uint64_t(free_count) * free_loc_size;
  const uint64_t start = header_size + entry_table + free_table;
  if (start > buffer_size) {
    return false;
  }
  *data_start = start;
  return true;
}

// Whether an entry's data, |size| bytes at |offset| from the start of the
// data, lies inside the buffer.
inline bool XdbfRangeFits(uint64_t data_start, uint32_t offset, uint32_t size,
                          uint64_t buffer_size) {
  // Each term is below 2^33, so none of this wraps.
  const uint64_t end = data_start + uint64_t(offset) + uint64_t(size);
  return end <= buffer_size;
}

}  // namespace xe

#endif  // XENIA_BASE_XDBF_BOUNDS_H_
