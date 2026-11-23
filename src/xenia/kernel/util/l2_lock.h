/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_L2_LOCK_H_
#define XENIA_KERNEL_UTIL_L2_LOCK_H_

#include <cstdint>
#include <map>
#include <mutex>

namespace xe {
namespace kernel {
namespace util {

// A tabela de KeLockL2 / KeUnlockL2 (kernel 1888, 0x8005CF18 e 0x8005D000;
// tabela em 0x80102B80, 20 bytes por entrada, índice sem checagem de limite).
// Cada entrada guarda o endereço, o tamanho, a máscara das CPUs que a
// seguram e dois argumentos que só são guardados. O trabalho no hardware da
// cache L2 não é emulado.
class L2LockTable {
 public:
  static constexpr uint32_t kConflict = 0xC0000001;

  // Com a entrada em uso por outro intervalo (endereço ou tamanho diferentes)
  // devolve 0xC0000001 sem mudar nada; senão grava e soma a CPU à máscara.
  uint32_t Lock(uint32_t index, uint32_t cpu, uint32_t address, uint32_t size,
                uint32_t arg_a, uint32_t arg_b) {
    std::lock_guard<std::mutex> guard(mutex_);
    Entry& e = entries_[index];
    if (e.mask != 0 && (e.address != address || e.size != size)) {
      return kConflict;
    }
    e.address = address;
    e.size = size;
    e.arg_a = arg_a;
    e.arg_b = arg_b;
    e.mask |= 1u << (cpu & 31);
    return 0;
  }

  // Tira a CPU da máscara (nada se ela não segurava) e zera a entrada quando
  // a máscara fica vazia.
  void Unlock(uint32_t index, uint32_t cpu) {
    std::lock_guard<std::mutex> guard(mutex_);
    auto it = entries_.find(index);
    if (it == entries_.end()) return;
    Entry& e = it->second;
    uint32_t bit = 1u << (cpu & 31);
    if (!(e.mask & bit)) return;
    e.mask &= ~bit;
    if (e.mask == 0) e = Entry{};
  }

  uint32_t mask(uint32_t index) {
    std::lock_guard<std::mutex> guard(mutex_);
    auto it = entries_.find(index);
    return it == entries_.end() ? 0 : it->second.mask;
  }
  uint32_t address(uint32_t index) {
    std::lock_guard<std::mutex> guard(mutex_);
    auto it = entries_.find(index);
    return it == entries_.end() ? 0 : it->second.address;
  }

 private:
  struct Entry {
    uint32_t address = 0;
    uint32_t size = 0;
    uint32_t mask = 0;
    uint32_t arg_a = 0;
    uint32_t arg_b = 0;
  };
  std::mutex mutex_;
  std::map<uint32_t, Entry> entries_;
};

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_L2_LOCK_H_
