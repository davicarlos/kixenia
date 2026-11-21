/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/memory.h"

#include "third_party/catch/include/catch.hpp"

namespace xe {
namespace test {

// A small heap of 16 pages of 4 KB at 0x10000000. Everything here only reserves
// pages, which touches the page table and not host memory, so membase can be
// nullptr (as in the PhysicalHeap tests), and host protection is skipped.
static constexpr uint32_t kHeapBase = 0x10000000;
static constexpr uint32_t kPageSize = 0x1000;
static constexpr uint32_t kPageCount = 16;
static constexpr uint32_t kHeapSize = kPageSize * kPageCount;

static void InitializeSmallHeap(VirtualHeap& heap) {
  heap.Initialize(nullptr, nullptr, HeapType::kGuestVirtual, kHeapBase,
                  kHeapSize, kPageSize);
  heap.set_skip_host_protect(true);
}

TEST_CASE("BaseHeap::AllocFixed range limits", "[memory]") {
  VirtualHeap heap;
  InitializeSmallHeap(heap);

  SECTION("the last page of the heap can be reserved") {
    REQUIRE(heap.AllocFixed(kHeapBase + (kPageCount - 1) * kPageSize, kPageSize,
                            kPageSize, kMemoryAllocationReserve,
                            kMemoryProtectRead));
  }

  SECTION("the whole heap can be reserved") {
    REQUIRE(heap.AllocFixed(kHeapBase, kHeapSize, kPageSize,
                            kMemoryAllocationReserve, kMemoryProtectRead));
  }

  SECTION("a range that ends one page past the heap is refused") {
    // The last page's index equals the page table size: it used to be allowed
    // and wrote one entry past the end of the table.
    REQUIRE_FALSE(heap.AllocFixed(kHeapBase + (kPageCount - 1) * kPageSize,
                                  2 * kPageSize, kPageSize,
                                  kMemoryAllocationReserve,
                                  kMemoryProtectRead));
  }

  SECTION("a range that starts past the heap is refused") {
    REQUIRE_FALSE(heap.AllocFixed(kHeapBase + kHeapSize, kPageSize, kPageSize,
                                  kMemoryAllocationReserve,
                                  kMemoryProtectRead));
  }
}

TEST_CASE("BaseHeap::Release of regions that are not allocated", "[memory]") {
  VirtualHeap heap;
  InitializeSmallHeap(heap);

  SECTION("the first page of a heap with a non-zero base, never allocated") {
    // Its page entry is all zero, which matches "a region that starts here"
    // for page 0 but has no pages: the table loop ran past the end of the
    // table.
    REQUIRE_FALSE(heap.Release(kHeapBase));
  }

  SECTION("a page that was never allocated") {
    REQUIRE_FALSE(heap.Release(kHeapBase + 4 * kPageSize));
  }

  SECTION("an address past the end of the heap") {
    REQUIRE_FALSE(heap.Release(kHeapBase + kHeapSize));
    REQUIRE_FALSE(heap.Release(0x20000000));
  }

  SECTION("an address below the heap") {
    REQUIRE_FALSE(heap.Release(kHeapBase - kPageSize));
    REQUIRE_FALSE(heap.Release(0));
  }

  SECTION("releasing the first page twice") {
    REQUIRE(heap.AllocFixed(kHeapBase, kPageSize, kPageSize,
                            kMemoryAllocationReserve, kMemoryProtectRead));
    uint32_t region_size = 0;
    REQUIRE(heap.Release(kHeapBase, &region_size));
    REQUIRE(region_size == kPageSize);
    // The second release finds an all-zero entry again.
    REQUIRE_FALSE(heap.Release(kHeapBase));
  }
}

TEST_CASE("BaseHeap::Release of an allocated region", "[memory]") {
  VirtualHeap heap;
  InitializeSmallHeap(heap);

  REQUIRE(heap.AllocFixed(kHeapBase + 2 * kPageSize, 3 * kPageSize, kPageSize,
                          kMemoryAllocationReserve, kMemoryProtectRead));

  SECTION("the region is released with its size") {
    uint32_t region_size = 0;
    REQUIRE(heap.Release(kHeapBase + 2 * kPageSize, &region_size));
    REQUIRE(region_size == 3 * kPageSize);
  }

  SECTION("an address inside the region, not at its start, is refused") {
    REQUIRE_FALSE(heap.Release(kHeapBase + 3 * kPageSize));
  }
}

}  // namespace test
}  // namespace xe

namespace xe {
namespace test {

TEST_CASE("BaseHeap::IsRangeCommitted", "[memory]") {
  VirtualHeap heap;
  InitializeSmallHeap(heap);
  // Pages 2 and 3 committed, 4 only reserved.
  REQUIRE(heap.AllocFixed(kHeapBase + 2 * kPageSize, 2 * kPageSize, kPageSize,
                          kMemoryAllocationReserve | kMemoryAllocationCommit,
                          kMemoryProtectRead | kMemoryProtectWrite));
  REQUIRE(heap.AllocFixed(kHeapBase + 4 * kPageSize, kPageSize, kPageSize,
                          kMemoryAllocationReserve, kMemoryProtectRead));

  SECTION("a range inside committed pages") {
    REQUIRE(heap.IsRangeCommitted(kHeapBase + 2 * kPageSize, 2 * kPageSize));
    REQUIRE(heap.IsRangeCommitted(kHeapBase + 2 * kPageSize + 8, 16));
  }

  SECTION("nothing is always committed") {
    REQUIRE(heap.IsRangeCommitted(kHeapBase + 9 * kPageSize, 0));
  }

  SECTION("a range that runs into a page that isn't committed") {
    REQUIRE_FALSE(
        heap.IsRangeCommitted(kHeapBase + 2 * kPageSize, 2 * kPageSize + 1));
    REQUIRE_FALSE(heap.IsRangeCommitted(kHeapBase + 4 * kPageSize, 1));
    REQUIRE_FALSE(heap.IsRangeCommitted(kHeapBase, 1));
  }

  SECTION("a size from the title that is far too big") {
    // 0xFFFFFFFF bytes was zeroed from the buffer.
    REQUIRE_FALSE(heap.IsRangeCommitted(kHeapBase + 2 * kPageSize, 0xFFFFFFFFu));
    REQUIRE_FALSE(heap.IsRangeCommitted(kHeapBase + 2 * kPageSize, kHeapSize));
  }

  SECTION("a range that leaves the heap, or wraps the address space") {
    REQUIRE_FALSE(heap.IsRangeCommitted(kHeapBase + kHeapSize, 1));
    REQUIRE_FALSE(heap.IsRangeCommitted(0xFFFFFFF0u, 0x20));
    REQUIRE_FALSE(heap.IsRangeCommitted(0, 1));
  }
}

}  // namespace test
}  // namespace xe

namespace xe {
namespace test {

TEST_CASE("BaseHeap::Decommit range limits", "[memory]") {
  VirtualHeap heap;
  InitializeSmallHeap(heap);
  REQUIRE(heap.AllocFixed(kHeapBase, 4 * kPageSize, kPageSize,
                          kMemoryAllocationReserve | kMemoryAllocationCommit,
                          kMemoryProtectRead | kMemoryProtectWrite));

  SECTION("a size near 4 GiB doesn't decommit the whole heap") {
    // round_up(0xFFFFFFFF, 0x1000) is 0: the last page was 0xFFFFFFFF, clamped
    // to the end of the heap, and every page lost its commit.
    REQUIRE_FALSE(heap.Decommit(kHeapBase, 0xFFFFFFFFu));
    REQUIRE(heap.IsRangeCommitted(kHeapBase, 4 * kPageSize));
  }

  SECTION("an address outside the heap decommits nothing") {
    // (address - base) / page wrapped and was clamped to the last page.
    REQUIRE_FALSE(heap.Decommit(kHeapBase + kHeapSize, kPageSize));
    REQUIRE_FALSE(heap.Decommit(kHeapBase - kPageSize, kPageSize));
    REQUIRE(heap.IsRangeCommitted(kHeapBase, 4 * kPageSize));
  }

  SECTION("a range that ends past the heap is refused, not clamped") {
    REQUIRE_FALSE(heap.Decommit(kHeapBase + 2 * kPageSize, kHeapSize));
    REQUIRE(heap.IsRangeCommitted(kHeapBase, 4 * kPageSize));
  }

  SECTION("an ordinary decommit still works") {
    REQUIRE(heap.Decommit(kHeapBase, kPageSize));
    REQUIRE_FALSE(heap.IsRangeCommitted(kHeapBase, 1));
    REQUIRE(heap.IsRangeCommitted(kHeapBase + kPageSize, 3 * kPageSize));
    // One byte is a page.
    REQUIRE(heap.Decommit(kHeapBase + 2 * kPageSize, 1));
    REQUIRE_FALSE(heap.IsRangeCommitted(kHeapBase + 2 * kPageSize, 1));
    REQUIRE(heap.IsRangeCommitted(kHeapBase + 3 * kPageSize, kPageSize));
  }

  SECTION("the last page of the heap can be decommitted") {
    REQUIRE(heap.AllocFixed(kHeapBase + (kPageCount - 1) * kPageSize,
                            kPageSize, kPageSize,
                            kMemoryAllocationReserve | kMemoryAllocationCommit,
                            kMemoryProtectRead | kMemoryProtectWrite));
    REQUIRE(heap.Decommit(kHeapBase + (kPageCount - 1) * kPageSize, kPageSize));
  }
}

}  // namespace test
}  // namespace xe
