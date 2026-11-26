/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_FSC_CACHE_COUNT_H_
#define XENIA_KERNEL_UTIL_FSC_CACHE_COUNT_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Contagem de elementos do cache do sistema de arquivos (kernel 17559).
// A busca 0x8006E4C8 troca o tipo 0 pelo tipo do processo atual: 1 usa o cache
// de título (0x801A5620), qualquer outro o de sistema (0x801A56C0); tipo 1 e 2
// vão direto; outros não têm cache.
// FscSetCacheElementCount (0x8006E920): sem cache ou contagem > 1024 dá
// 0xC000000D (0x8006E954, 0x8006E9BC); senão o cache cresce ou encolhe e a
// contagem fica em +0x14. FscGetCacheElementCount (0x8006E9D0) devolve +0x14,
// ou 0 sem cache. (A falta de memória ao crescer, 0xC000009A, não ocorre aqui.)
// Valores iniciais: o boot põe 64 no cache de sistema (0x8006F284) e a carga
// de cada título põe no de título o campo XEX DEFAULT_FILESYSTEM_CACHE_SIZE
// (0x20301) ou 16 sem ele (0x8007B17C..9C), pelo próprio Set.
constexpr uint32_t kFscStatusInvalidParameter = 0xC000000D;
constexpr uint32_t kFscMaxElements = 1024;
constexpr uint32_t kFscDefaultTitleElements = 16;
constexpr uint32_t kFscDefaultSystemElements = 64;

class FscCacheCounts {
 public:
  // Índice do cache (0 = título, 1 = sistema) ou -1.
  static int Resolve(uint32_t type, uint32_t current_process_type) {
    if (type == 0) {
      return current_process_type == 1 ? 0 : 1;
    }
    if (type == 1) return 0;
    if (type == 2) return 1;
    return -1;
  }

  uint32_t Set(uint32_t type, uint32_t current_process_type, uint32_t count) {
    const int index = Resolve(type, current_process_type);
    if (index < 0 || count > kFscMaxElements) {
      return kFscStatusInvalidParameter;
    }
    counts_[index] = count;
    return 0;
  }

  uint32_t Get(uint32_t type, uint32_t current_process_type) const {
    const int index = Resolve(type, current_process_type);
    return index < 0 ? 0 : counts_[index];
  }

 private:
  uint32_t counts_[2] = {kFscDefaultTitleElements, kFscDefaultSystemElements};
};

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_FSC_CACHE_COUNT_H_
