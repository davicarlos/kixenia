/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_RWLOCK_RELEASE_H_
#define XENIA_KERNEL_UTIL_RWLOCK_RELEASE_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Os contadores de um ERWLOCK: +0 lock_count, +4 writers_waiting,
// +8 readers_waiting, +12 readers_entry.
struct RwLockCounts {
  int32_t lock_count;
  uint32_t writers_waiting;
  uint32_t readers_waiting;
  uint32_t readers_entry;
};

enum class RwLockWake { kNone, kWriter, kReaders };

struct RwLockReleasePlan {
  RwLockWake wake;
  uint32_t readers;  // quantos leitores liberar no semáforo (kReaders).
};

// Kernel 17559, ExReleaseReadWriteLock (0x800643D8), já com o spinlock
// tomado. Atualiza os contadores e diz quem acordar depois de soltar o
// spinlock. Sem leitores dentro e sem leitores esperando, a vez passa a
// um escritor (0x80064434): writers_waiting-1 e KeSetEvent.
inline RwLockReleasePlan ReleaseReadWriteLock(RwLockCounts& c) {
  if (--c.lock_count < 0) {
    c.readers_entry = 0;
    return {RwLockWake::kNone, 0};
  }
  if (c.readers_entry != 0) {
    if (--c.readers_entry != 0) {
      return {RwLockWake::kNone, 0};
    }
  } else if (c.readers_waiting != 0) {
    const uint32_t readers = c.readers_waiting;
    c.readers_entry = readers;
    c.readers_waiting = 0;
    return {RwLockWake::kReaders, readers};
  }
  c.writers_waiting--;
  return {RwLockWake::kWriter, 0};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_RWLOCK_RELEASE_H_
