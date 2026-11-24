/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_PDATA_LOOKUP_H_
#define XENIA_KERNEL_UTIL_PDATA_LOOKUP_H_

#include <cstddef>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Entrada do .pdata do Xbox 360, lida do kernel 1888 (busca em 0x8006EBE8).
// Já em ordem do host. word1: bits 8..29 = comprimento em palavras de 4 bytes
// (o kernel faz (word1 >> 6) & 0x00FFFFFC), bits 30..31 = 0xC0000000 quando há
// handler (conferido em RtlUnwind); o dado do handler fica em [begin - 4].
struct PdataEntry {
  uint32_t begin;
  uint32_t word1;
};

inline uint32_t PdataLengthBytes(uint32_t word1) {
  return (word1 >> 6) & 0x00FFFFFCu;
}

inline uint32_t PdataEnd(const PdataEntry& e) {
  return e.begin + PdataLengthBytes(e.word1);
}

// Busca binária como a do kernel: pc < begin desce, pc >= end sobe.
// Devolve o índice ou -1. A tabela precisa estar ordenada por begin.
// `Entry` só precisa de `begin` e `word1` convertíveis para uint32_t (por
// exemplo, com campos xe::be<uint32_t> lidos direto da memória do convidado).
template <typename Entry>
inline int64_t FindPdataEntry(const Entry* table, size_t count, uint32_t pc) {
  int64_t lo = 0;
  int64_t hi = int64_t(count) - 1;
  while (lo <= hi) {
    const int64_t mid = (lo + hi) / 2;
    const uint32_t begin = table[mid].begin;
    if (pc < begin) {
      hi = mid - 1;
    } else if (pc >= begin + PdataLengthBytes(table[mid].word1)) {
      lo = mid + 1;
    } else {
      return mid;
    }
  }
  return -1;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_PDATA_LOOKUP_H_
