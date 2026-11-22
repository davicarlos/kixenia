/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_LAST_ACTION_PRESS_H_
#define XENIA_KERNEL_UTIL_LAST_ACTION_PRESS_H_

#include <cstdint>
#include <cstring>
#include <vector>

namespace xe {
namespace kernel {
namespace util {

// XCustomGetLastActionPressEx (0x816CCA10, xam 17559). O módulo guarda o último
// toque de ação num objeto global: { u32 a; u32 b; u64 c; dados[1024]; u16 len }.
// O leitor entrega o que há e zera o objeto. Resultado: 232 (ERROR_NO_DATA)
// quando c == 0 (nada guardado), 0 quando há um toque, e 122
// (ERROR_INSUFFICIENT_BUFFER) sem consumir nada quando o chamador passa um
// tamanho menor que o guardado.
struct LastActionPress {
  uint32_t a = 0;
  uint32_t b = 0;
  uint64_t c = 0;
  uint16_t len = 0;
  std::vector<uint8_t> data;
};

constexpr uint32_t kActionOk = 0;
constexpr uint32_t kActionInsufficientBuffer = 122;
constexpr uint32_t kActionNoData = 232;
constexpr uint16_t kActionMaxData = 1024;

struct LastActionTake {
  uint32_t status = kActionNoData;
  bool consumed = false;  // false só no caso de buffer insuficiente
  uint32_t a = 0;
  uint32_t b = 0;
  uint64_t c = 0;
  uint16_t len = 0;  // novo valor para *len_ptr
  std::vector<uint8_t> data;
};

// `has_len`: o chamador passou o ponteiro do tamanho; `caller_len` é o valor
// que ele continha.
inline LastActionTake TakeLastActionPress(LastActionPress& state, bool has_len,
                                          uint16_t caller_len) {
  LastActionTake out;
  if (has_len && caller_len < state.len) {
    out.status = kActionInsufficientBuffer;
    out.len = state.len;
    return out;
  }
  out.consumed = true;
  out.a = state.a;
  out.b = state.b;
  out.c = state.c;
  out.len = state.len;
  out.data = state.data;
  out.status = state.c == 0 ? kActionNoData : kActionOk;
  state = LastActionPress{};
  return out;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_LAST_ACTION_PRESS_H_
