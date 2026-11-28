/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_AVATAR_ASSET_ENUM_H_
#define XENIA_KERNEL_UTIL_AVATAR_ASSET_ENUM_H_

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <set>
#include <span>
#include <vector>

namespace xe {
namespace kernel {
namespace util {
namespace avatar_asset_enum {

// XamUserCreateAvatarAssetEnumerator (xam 17559 ordinal 0x802, 0x81670040)
// and its XamEnumerate (0xB0070, 0x819082C8 -> 0x81929FF8 -> 0x8192D3B0).

// A 52-byte XUSER_AVATARASSET record; with any of the string flags (7) each
// item also needs 464 bytes of strings (0x8192D720).
constexpr uint32_t kRecordBytes = 52;
constexpr uint32_t kStringBytes = 464;
// The xam copies each GPD entry into 508 bytes and fails a larger one
// (0x81924640).
constexpr size_t kEntryMaxBytes = 508;

// Win32 results of the enumeration.
constexpr uint32_t kSuccess = 0;
constexpr uint32_t kNoMoreFiles = 18;          // 0x80070012
constexpr uint32_t kInvalidParameter = 87;     // 0x80070057
constexpr uint32_t kInsufficientBuffer = 122;  // 0x8007007A

// *pcbBuffer (0x816700E8): cItem records, with strings when flags & 7.
inline uint32_t BufferSize(uint32_t item_count, uint32_t flags) {
  return item_count * ((flags & 7) ? kRecordBytes + kStringBytes
                                   : kRecordBytes);
}

// The keys in the order the xam walks them. It walks the 16-byte items
// {entry id, sync id} of the section's list entry from the last to the
// first (0x8192A0F8). Kixenia keeps no such list in the GPDs it writes, so
// entries missing from it come first (as the newest), in the reverse of
// their stored order; without a list that is all of them.
inline std::vector<uint64_t> WalkOrder(std::span<const uint8_t> sync_list,
                                       const std::vector<uint64_t>& stored) {
  std::vector<uint64_t> listed;
  for (size_t i = 0; i + 16 <= sync_list.size(); i += 16) {
    uint64_t id = 0;
    for (size_t b = 0; b < 8; ++b) {
      id = id << 8 | sync_list[i + b];
    }
    listed.push_back(id);
  }
  const std::set<uint64_t> in_list(listed.begin(), listed.end());
  std::vector<uint64_t> order;
  for (size_t i = stored.size(); i-- > 0;) {
    if (!in_list.count(stored[i])) {
      order.push_back(stored[i]);
    }
  }
  for (size_t i = listed.size(); i-- > 0;) {
    order.push_back(listed[i]);
  }
  return order;
}

struct WriteResult {
  uint32_t status = kSuccess;  // kSuccess, kNoMoreFiles or kInsufficientBuffer
  uint32_t written = 0;        // items returned
  uint32_t consumed = 0;       // how far the start index advances
};

namespace detail {
inline uint32_t LoadBe32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 |
         p[3];
}
inline void StoreBe32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24);
  p[1] = uint8_t(v >> 16);
  p[2] = uint8_t(v >> 8);
  p[3] = uint8_t(v);
}
}  // namespace detail

// Writes one XamEnumerate's records into buffer (buffer_size bytes, at guest
// address guest_buffer). entries[i] is the raw GPD entry of the i-th key in
// WalkOrder, empty when the section lacks it. item_count is the handle's
// cItem, flags its detail flags and start its current index.
//
// - Records go at the start, strings after item_count * 52 bytes
//   (0x81908328).
// - The start index items are skipped (0x8192A0DC).
// - A missing entry is skipped and counted as failed (0x8192A170).
// - Room for fewer than 52 bytes of record, or 464 of strings, or an entry
//   over 508 bytes ends the call with 122, no items returned and the index
//   unchanged, although records may already be in the buffer (0x8192D6D8).
// - No item written gives 18 and leaves the index; otherwise it advances by
//   the items written and the failed ones (0x819083DC).
inline WriteResult WriteRecords(uint8_t* buffer, uint32_t guest_buffer,
                                uint32_t buffer_size, uint32_t item_count,
                                uint32_t flags, uint32_t start,
                                const std::vector<std::vector<uint8_t>>& entries) {
  using detail::LoadBe32;
  using detail::StoreBe32;
  WriteResult result;
  const uint64_t records_bytes = uint64_t(item_count) * kRecordBytes;
  if (buffer_size < records_bytes) {
    result.status = kInsufficientBuffer;
    return result;
  }
  uint32_t record = 0;
  uint32_t record_left = uint32_t(records_bytes);
  uint32_t strings = uint32_t(records_bytes);
  uint32_t strings_left = buffer_size - uint32_t(records_bytes);
  uint32_t skip = start;
  uint32_t written = 0;
  uint32_t failed = 0;
  for (const auto& source : entries) {
    if (skip) {
      --skip;
      continue;
    }
    if (record_left < kRecordBytes ||
        ((flags & 7) && strings_left < kStringBytes)) {
      result.status = kInsufficientBuffer;
      return result;
    }
    if (source.empty()) {
      ++failed;
      continue;
    }
    if (source.size() > kEntryMaxBytes) {
      result.status = kInsufficientBuffer;
      return result;
    }
    // The xam's 508-byte copy, its last character forced to 0.
    std::array<uint8_t, kEntryMaxBytes> e = {};
    std::memcpy(e.data(), source.data(), source.size());
    e[kEntryMaxBytes - 2] = 0;
    e[kEntryMaxBytes - 1] = 0;
    const size_t entry_size = source.size();

    // 0x8192D3D0-0x8192D450.
    uint8_t* r = buffer + record;
    std::memset(r, 0, kRecordBytes);
    StoreBe32(r + 0, uint32_t(e[8]) << 8 | e[9]);  // asset id bytes 4..5
    std::memcpy(r + 4, e.data() + 4, 16);
    StoreBe32(r + 32, LoadBe32(e.data() + 20));
    const uint32_t award_flags = LoadBe32(e.data() + 24);
    if (award_flags & 0x10000) {  // 0x8192D774
      std::memcpy(r + 36, e.data() + 28, 8);
    }
    StoreBe32(r + 44, award_flags);
    StoreBe32(r + 48, LoadBe32(e.data() + 36));

    // Name, earned and unearned descriptions, one after another from the
    // entry's own size (0x8192D4B8 -> 0x819296C0, 0x819295F0).
    size_t cursor = LoadBe32(e.data());
    constexpr std::array<std::pair<uint32_t, uint32_t>, 3> kStrings = {
        {{1, 20}, {2, 24}, {4, 28}}};
    for (const auto& [bit, field] : kStrings) {
      size_t length = 0;  // characters with the terminator
      if (cursor < entry_size) {
        size_t chars = 0;
        while (cursor + 2 * chars + 1 < kEntryMaxBytes &&
               (e[cursor + 2 * chars] || e[cursor + 2 * chars + 1])) {
          ++chars;
        }
        length = chars + 1;
      }
      if ((flags & bit) && length && strings_left >= 2) {
        const size_t copy = std::min<size_t>(length - 1, strings_left / 2 - 1);
        std::memcpy(buffer + strings, e.data() + cursor, 2 * copy);
        buffer[strings + 2 * copy] = 0;
        buffer[strings + 2 * copy + 1] = 0;
        StoreBe32(r + field, guest_buffer + strings);
        strings += uint32_t(2 * (copy + 1));
        strings_left -= uint32_t(2 * (copy + 1));
      }
      cursor += 2 * length;
    }

    record += kRecordBytes;
    record_left -= kRecordBytes;
    if (++written >= item_count) {
      break;
    }
  }
  if (!written) {
    result.status = kNoMoreFiles;
    return result;
  }
  result.written = written;
  result.consumed = written + failed;
  return result;
}

}  // namespace avatar_asset_enum
}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_AVATAR_ASSET_ENUM_H_
