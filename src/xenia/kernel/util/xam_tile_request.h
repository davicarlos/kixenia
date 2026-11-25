/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XAM_TILE_REQUEST_H_
#define XENIA_KERNEL_UTIL_XAM_TILE_REQUEST_H_

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace xe {
namespace kernel {
namespace util {

// XamReadTileToTexture (xam 17559, 0x81670CB8) manda a mensagem 0xB0032 ao app
// 0xFB e converte o HRESULT (0x81670D04..0x81670D3C): erro diferente de
// 0x800703E5 dá 1627 (ERROR_FUNCTION_FAILED); senão, com overlapped dá 997
// (IO_PENDING); sem overlapped, 0 no sucesso e 1627 no erro.
constexpr uint32_t kTileErrorFunctionFailed = 1627;
constexpr uint32_t kTileErrorIoPending = 997;

inline uint32_t XamReadTileResult(uint32_t hresult, bool has_overlapped) {
  const bool failed = (hresult & 0x80000000u) != 0;
  if (failed && hresult != 0x800703E5u) {
    return kTileErrorFunctionFailed;
  }
  if (has_overlapped) {
    return kTileErrorIoPending;
  }
  return failed ? kTileErrorFunctionFailed : 0;
}

// Copia uma imagem ARGB (width x height, linhas contíguas) para um buffer de
// |dest_height| linhas com |dest_stride| bytes cada, sem passar do buffer:
// cada linha leva no máximo min(width * 4, stride) bytes.
inline void CopyTileRows(const uint8_t* source, uint32_t width, uint32_t height,
                         uint8_t* dest, uint32_t dest_stride,
                         uint32_t dest_height) {
  const uint32_t row_bytes = std::min(width * 4u, dest_stride);
  const uint32_t rows = std::min(height, dest_height);
  for (uint32_t y = 0; y < rows; ++y) {
    std::memcpy(dest + size_t(y) * dest_stride,
                source + size_t(y) * width * 4u, row_bytes);
  }
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XAM_TILE_REQUEST_H_
