/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XINPUT_CAPS_PLAN_H_
#define XENIA_KERNEL_UTIL_XINPUT_CAPS_PLAN_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// XamInputGetCapabilitiesEx(versão, usuário, flags, caps) (xam 17559,
// 0x816F12B8): versão comparada só nos 16 bits baixos (> 1 dá 50,
// 0x816F12C4..E0); flags 0 vira 3; zera 32 bytes de caps; o retorno começa em
// 1627. Os bits 0x01/0x08 (controle), 0x10, 0x20 e 0x02 (teclado) consultam o
// dispositivo da porta pelo resolvedor 0x816D8A58, que falha com usuário >= 4
// (0xFF incluso; o bit ANY_USER 0x40000000 não é olhado). Sem nenhum desses
// bits, o retorno fica 1627.
constexpr uint32_t kXInputCapsRecognizedFlags = 0x3B;
constexpr uint32_t kXInputCapsNotSupported = 50;
constexpr uint32_t kXInputCapsNotConnected = 0x48F;
constexpr uint32_t kXInputCapsFunctionFailed = 1627;

struct XInputCapsPlan {
  uint32_t early_error;  // 0 = segue para a consulta
  uint32_t flags;        // flags efetivas
};

inline XInputCapsPlan PlanXInputCapabilitiesEx(uint32_t version,
                                               uint32_t user_index,
                                               uint32_t flags) {
  if ((version & 0xFFFF) > 1) {
    return {kXInputCapsNotSupported, flags};
  }
  if (!flags) {
    flags = 3;
  }
  if (!(flags & kXInputCapsRecognizedFlags)) {
    return {kXInputCapsFunctionFailed, flags};
  }
  if (user_index >= 4) {
    return {kXInputCapsNotConnected, flags};
  }
  return {0, flags};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XINPUT_CAPS_PLAN_H_
