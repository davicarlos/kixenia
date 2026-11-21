/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_BASE_SAFE_EXTRACT_H_
#define XENIA_BASE_SAFE_EXTRACT_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>

namespace xe {
namespace filesystem {

// Joins a path that came from inside a package (a file's path in a game's
// disc image or content container) onto a directory on the host, and refuses a
// path that would end up outside it. Such a path is not trusted: a package can
// name a file "../../x", and joining an absolute path with operator/ replaces
// the base altogether, so extracting it wrote wherever the package said.
//
// A leading root (a "/" that only means "from the top of the package") is
// dropped, so the path stays relative to the base. A ".." component, anywhere,
// is refused, as is anything that doesn't leave a path under the base. An empty
// path gives the base itself, which is what the package's root directory is.
// Returns false, leaving |out| untouched, when the path is refused.
inline bool JoinWithinBase(const std::filesystem::path& base,
                           const std::filesystem::path& relative,
                           std::filesystem::path* out) {
  const std::filesystem::path stripped = relative.relative_path();
  for (const auto& part : stripped) {
    if (part == "..") {
      return false;
    }
  }
  // base / "" would add a trailing separator to the base.
  *out = stripped.empty() ? base : base / stripped;
  return true;
}

enum class CopyResult {
  kDone,
  // The source reported an error.
  kReadFailed,
  // The source gave no bytes before the whole size was copied (it is shorter
  // than it said, or damaged). This used to be an endless loop.
  kShortRead,
  kWriteFailed,
};

// Copies |size| bytes in pieces of at most buffer.size(): read(offset, buffer,
// &bytes_read) fills the start of the buffer and returns false on an error, and
// write(data, count) writes what was read and returns false on an error. It
// stops at the first problem instead of retrying: a source that returns no
// bytes would otherwise be asked again for ever, which is what extracting a
// truncated package did. At most |size| bytes are written, even when the
// source returns more than was asked for.
template <typename ReadFn, typename WriteFn>
CopyResult CopyInPieces(uint64_t size, std::span<uint8_t> buffer, ReadFn&& read,
                        WriteFn&& write) {
  uint64_t offset = 0;
  while (offset < size) {
    size_t bytes_read = 0;
    if (!read(offset, buffer, &bytes_read)) {
      return CopyResult::kReadFailed;
    }
    if (bytes_read == 0) {
      return CopyResult::kShortRead;
    }
    const size_t count = static_cast<size_t>(
        std::min<uint64_t>({bytes_read, buffer.size(), size - offset}));
    if (!write(buffer.data(), count)) {
      return CopyResult::kWriteFailed;
    }
    offset += count;
  }
  return CopyResult::kDone;
}

}  // namespace filesystem
}  // namespace xe

#endif  // XENIA_BASE_SAFE_EXTRACT_H_
