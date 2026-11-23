/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_STRING_CONVERT_H_
#define XENIA_KERNEL_UTIL_STRING_CONVERT_H_

#include <cstddef>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// RtlMultiByteToUnicodeN (kernel 1888, 0x8006CD30): copia n = min(destlen / 2,
// srclen) bytes sem sinal para n palavras de 16 bits, sem terminador. O kernel
// grava n * 2 em *written antes de copiar. Devolve n (palavras copiadas).
// |Dest| e |Src| só precisam de operator[] (ponteiros do host ou os
// ponteiros do convidado com troca de ordem).
inline size_t PlanMultiByteToUnicodeN(size_t src_len, size_t dest_len_bytes) {
  size_t n = dest_len_bytes >> 1;
  return src_len < n ? src_len : n;
}
template <typename Dest, typename Src>
size_t MultiByteToUnicodeN(const Src& src, size_t src_len,
                           size_t dest_len_bytes, Dest&& dest,
                           size_t* written_bytes = nullptr) {
  size_t n = PlanMultiByteToUnicodeN(src_len, dest_len_bytes);
  if (written_bytes) *written_bytes = n << 1;
  for (size_t i = 0; i < n; ++i) dest[i] = static_cast<uint16_t>(src[i]);
  return n;
}

// RtlUnicodeToMultiByteN (kernel 1888, 0x8006CDA8): n = min(srclen / 2,
// destlen); cada palavra c vira c se c < 256, senão '?'; sem terminador. O
// kernel grava n em *written. Devolve n (bytes gravados).
template <typename Dest, typename Src>
size_t UnicodeToMultiByteN(const Src& src, size_t src_len_bytes,
                           size_t dest_len, Dest&& dest,
                           size_t* written_bytes = nullptr) {
  size_t n = src_len_bytes >> 1;
  if (dest_len < n) n = dest_len;
  if (written_bytes) *written_bytes = n;
  for (size_t i = 0; i < n; ++i) {
    uint16_t c = static_cast<uint16_t>(src[i]);
    dest[i] = c < 256 ? static_cast<uint8_t>(c) : '?';
  }
  return n;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_STRING_CONVERT_H_
