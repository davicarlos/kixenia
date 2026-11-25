/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_MM_STATISTICS_H_
#define XENIA_KERNEL_UTIL_MM_STATISTICS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// MmQueryStatistics no kernel 17559 (0x80081128): tamanho < 104 devolve
// STATUS_INVALID_PARAMETER; senão o preenchimento (0x80080FF4) grava +4..+100,
// sem tocar o campo de tamanho (+0), e com tamanho >= 112 grava também +104 e
// +108 (0x80080FFC, 0x80081110..0x80081120). O 1888 aceitava só == 104.
constexpr uint32_t kMmStatisticsBaseSize = 104;
constexpr uint32_t kMmStatisticsExtendedSize = 112;

struct MmStatisticsLayout {
  bool accepted;
  bool write_extended;  // grava os dois campos de +104 e +108
};

inline MmStatisticsLayout MmStatisticsLayoutForSize(uint32_t size) {
  if (size < kMmStatisticsBaseSize) {
    return {false, false};
  }
  return {true, size >= kMmStatisticsExtendedSize};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_MM_STATISTICS_H_
