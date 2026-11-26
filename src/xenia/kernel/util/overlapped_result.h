/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_OVERLAPPED_RESULT_H_
#define XENIA_KERNEL_UTIL_OVERLAPPED_RESULT_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// XamGetOverlappedResult(overlapped, &tamanho, esperar) (xam 17559,
// 0x816A2898..924):
//   - InternalLow (+0) != 997 (ERROR_IO_PENDING): vai ao fim;
//   - pendente, sem esperar ou sem evento (+12): devolve 996
//     (ERROR_IO_INCOMPLETE);
//   - senão NtWaitForSingleObjectEx(evento, 1, 0, NULL); status negativo
//     devolve RtlNtStatusToDosError(status) sem tocar no tamanho;
//   - fim: *tamanho = InternalHigh (+4) se o ponteiro não for nulo, e devolve
//     InternalLow RELIDO do overlapped (o resultado da operação, não o da
//     espera).
constexpr uint32_t kOverlappedPending = 997;
constexpr uint32_t kOverlappedIncomplete = 996;

enum class OverlappedStep { kFinish, kIncomplete, kWait };

inline OverlappedStep OverlappedResultStep(uint32_t internal_low, bool wait,
                                           uint32_t event_handle) {
  if (internal_low != kOverlappedPending) {
    return OverlappedStep::kFinish;
  }
  if (!wait || !event_handle) {
    return OverlappedStep::kIncomplete;
  }
  return OverlappedStep::kWait;
}

// Depois da espera: true = seguir para o fim (relê o overlapped); false =
// devolver o erro convertido do status.
inline bool OverlappedWaitSucceeded(uint32_t wait_status) {
  return static_cast<int32_t>(wait_status) >= 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_OVERLAPPED_RESULT_H_
