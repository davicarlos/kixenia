/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_ENCRYPTED_MEMORY_FREE_H_
#define XENIA_KERNEL_UTIL_ENCRYPTED_MEMORY_FREE_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// The encrypted region NtAllocateEncryptedMemory hands out, in 64 KiB units.
constexpr uint32_t kEncryptedMemoryBase = 0x8C000000;
constexpr uint32_t kEncryptedMemoryEnd = 0x90000000;
constexpr uint32_t kEncryptedMemoryGranularity = 64 * 1024;

constexpr uint32_t kEncryptedFreeInvalidParameter = 0xC000000D;
constexpr uint32_t kEncryptedFreeNotAllocated = 0xC00000A0;
constexpr uint32_t kEncryptedFreeNotAtBase = 0xC000009F;

// Kernel 17559, NtFreeEncryptedMemory (0x80082FD8): the address comes by
// value. A process type other than 0..2 or an address outside the region is
// STATUS_INVALID_PARAMETER; the address is rounded down to the granularity
// and must name an allocation (MEMORY_NOT_ALLOCATED) at its base
// (FREE_VM_NOT_AT_BASE). Returns 0 when the allocation may be freed.
constexpr uint32_t EncryptedMemoryFreeStatus(uint32_t process_type,
                                             uint32_t address, bool allocated,
                                             uint32_t allocation_base) {
  if (process_type > 2) {
    return kEncryptedFreeInvalidParameter;
  }
  if (address < kEncryptedMemoryBase || address >= kEncryptedMemoryEnd) {
    return kEncryptedFreeInvalidParameter;
  }
  if (!allocated) {
    return kEncryptedFreeNotAllocated;
  }
  const uint32_t rounded = address & ~(kEncryptedMemoryGranularity - 1);
  if (rounded != allocation_base) {
    return kEncryptedFreeNotAtBase;
  }
  return 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_ENCRYPTED_MEMORY_FREE_H_
