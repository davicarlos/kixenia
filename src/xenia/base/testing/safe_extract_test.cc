/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <algorithm>
#include <cstring>
#include <vector>

#include "third_party/catch/include/catch.hpp"

#include "xenia/base/safe_extract.h"

namespace xe {
namespace test {

using filesystem::CopyInPieces;
using filesystem::CopyResult;
using filesystem::JoinWithinBase;

TEST_CASE("JoinWithinBase keeps extracted files under the base", "[filesystem]") {
  const std::filesystem::path base = "/dest/Game";
  std::filesystem::path out = "unchanged";

  SECTION("ordinary paths are joined") {
    REQUIRE(JoinWithinBase(base, "a/b.txt", &out));
    REQUIRE(out == std::filesystem::path("/dest/Game/a/b.txt"));
    REQUIRE(JoinWithinBase(base, "file.bin", &out));
    REQUIRE(out == std::filesystem::path("/dest/Game/file.bin"));
  }

  SECTION("an empty path is the base, the package's root directory") {
    REQUIRE(JoinWithinBase(base, "", &out));
    REQUIRE(out == base);
  }

  SECTION("a leading root only means the top of the package") {
    // operator/ with an absolute path replaces the base, so "/etc/x" went to
    // /etc/x.
    REQUIRE(JoinWithinBase(base, "/etc/x", &out));
    REQUIRE(out == std::filesystem::path("/dest/Game/etc/x"));
  }

  SECTION("a .. component is refused wherever it is") {
    out = "unchanged";
    REQUIRE_FALSE(JoinWithinBase(base, "..", &out));
    REQUIRE_FALSE(JoinWithinBase(base, "../x", &out));
    REQUIRE_FALSE(JoinWithinBase(base, "a/../../x", &out));
    REQUIRE_FALSE(JoinWithinBase(base, "a/b/../c", &out));
    REQUIRE_FALSE(JoinWithinBase(base, "/../x", &out));
    // The output is left alone when the path is refused.
    REQUIRE(out == std::filesystem::path("unchanged"));
  }

  SECTION("names that only contain dots are fine") {
    REQUIRE(JoinWithinBase(base, "a/..b/c..", &out));
    REQUIRE(out == std::filesystem::path("/dest/Game/a/..b/c.."));
  }
}

namespace {

// A source of |data| that gives at most |per_read| bytes a call, and stops
// giving any after |stop_after| bytes (a truncated package).
struct FakeSource {
  std::vector<uint8_t> data;
  size_t per_read = 4;
  size_t stop_after = SIZE_MAX;
  bool fail_at_offset_enabled = false;
  uint64_t fail_at_offset = 0;
  size_t reads = 0;
  // Gives more than the buffer or the size asked for.
  bool give_too_much = false;

  bool Read(uint64_t offset, std::span<uint8_t> buffer, size_t* bytes_read) {
    ++reads;
    REQUIRE(reads < 1000);  // A runaway loop fails the test instead of hanging.
    if (fail_at_offset_enabled && offset >= fail_at_offset) {
      return false;
    }
    size_t available = offset < std::min(data.size(), stop_after)
                           ? std::min(data.size(), stop_after) - offset
                           : 0;
    size_t count = std::min({available, per_read, buffer.size()});
    std::memcpy(buffer.data(), data.data() + offset, count);
    *bytes_read = give_too_much && count ? count + 100 : count;
    return true;
  }
};

std::vector<uint8_t> Sequence(size_t size) {
  std::vector<uint8_t> data(size);
  for (size_t i = 0; i < size; ++i) {
    data[i] = static_cast<uint8_t>(i);
  }
  return data;
}

}  // namespace

TEST_CASE("CopyInPieces stops where the source stops", "[filesystem]") {
  std::vector<uint8_t> buffer(4);
  std::vector<uint8_t> written;
  auto write = [&](const uint8_t* data, size_t count) {
    written.insert(written.end(), data, data + count);
    return true;
  };

  SECTION("a whole source is copied in pieces") {
    FakeSource source;
    source.data = Sequence(10);
    auto read = [&](uint64_t offset, std::span<uint8_t> b, size_t* n) {
      return source.Read(offset, b, n);
    };
    REQUIRE(CopyInPieces(10, buffer, read, write) == CopyResult::kDone);
    REQUIRE(written == source.data);
  }

  SECTION("a source shorter than its size ends with a short read, not forever") {
    // 10 bytes were promised and 6 exist. The old loop asked again for ever,
    // as the 0 bytes it got never lowered what was left, and wrote nothing.
    FakeSource source;
    source.data = Sequence(10);
    source.stop_after = 6;
    auto read = [&](uint64_t offset, std::span<uint8_t> b, size_t* n) {
      return source.Read(offset, b, n);
    };
    REQUIRE(CopyInPieces(10, buffer, read, write) == CopyResult::kShortRead);
    REQUIRE(written.size() == 6);
  }

  SECTION("a read error stops the copy") {
    FakeSource source;
    source.data = Sequence(10);
    source.fail_at_offset_enabled = true;
    source.fail_at_offset = 4;
    auto read = [&](uint64_t offset, std::span<uint8_t> b, size_t* n) {
      return source.Read(offset, b, n);
    };
    REQUIRE(CopyInPieces(10, buffer, read, write) == CopyResult::kReadFailed);
    REQUIRE(written.size() == 4);
  }

  SECTION("a write error stops the copy") {
    FakeSource source;
    source.data = Sequence(10);
    auto read = [&](uint64_t offset, std::span<uint8_t> b, size_t* n) {
      return source.Read(offset, b, n);
    };
    auto failing_write = [&](const uint8_t*, size_t) { return false; };
    REQUIRE(CopyInPieces(10, buffer, read, failing_write) ==
            CopyResult::kWriteFailed);
  }

  SECTION("no more than the size is written, even if more is reported read") {
    // remaining_size -= bytes_read wrapped around when a read reported more than
    // was left, which also made the loop endless.
    FakeSource source;
    source.data = Sequence(10);
    source.give_too_much = true;
    auto read = [&](uint64_t offset, std::span<uint8_t> b, size_t* n) {
      return source.Read(offset, b, n);
    };
    REQUIRE(CopyInPieces(10, buffer, read, write) == CopyResult::kDone);
    REQUIRE(written == source.data);
  }

  SECTION("a size of 0 copies nothing and reads nothing") {
    FakeSource source;
    source.data = Sequence(10);
    auto read = [&](uint64_t offset, std::span<uint8_t> b, size_t* n) {
      return source.Read(offset, b, n);
    };
    REQUIRE(CopyInPieces(0, buffer, read, write) == CopyResult::kDone);
    REQUIRE(source.reads == 0);
    REQUIRE(written.empty());
  }
}

}  // namespace test
}  // namespace xe
