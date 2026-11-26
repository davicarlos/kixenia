/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_USER_DEVICE_CONTEXT_H_
#define XENIA_KERNEL_UTIL_USER_DEVICE_CONTEXT_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// XamUserGetDeviceContext(usuário, classe, &contexto) (xam 17559 0x816D8A58):
// usuário >= 4 (inclusive XUserIndexAny) devolve 0x8007048F sem escrever na
// saída; senão lê a entrada (usuário * 8 + classe) da tabela em [0x81A82FF4]:
// sem dispositivo (+8 == 0) devolve 0x8007048F sem escrever, com dispositivo
// grava o contexto (+12) e devolve 0. A tabela só é preenchida por 0x816D8CD8,
// quando um dispositivo da classe chega. A classe 1 é o headset (0x816D8D2C
// aceita os tipos 0x4xxxxxxx e 0x7xxxxxxx; a voz registra 0x70000000 em
// 0x816FB7F8..80C), que o emulador não tem; a classe 4 é o microfone, que só
// existe com allow_mic_initialization. As outras classes seguem o usuário
// logado, como antes.
constexpr uint32_t kUserDeviceNotConnected = 0x8007048F;
constexpr uint32_t kUserDeviceClassHeadset = 1;
constexpr uint32_t kUserDeviceClassMic = 4;
constexpr uint32_t kUserDeviceMicContext = 0x60000000;  // DEVICE_TYPE_MIC_2

struct UserDeviceContextResult {
  uint32_t status;
  bool write;
  uint32_t context;
};

inline UserDeviceContextResult UserDeviceContext(uint32_t user_index,
                                                 uint32_t device_class,
                                                 bool user_signed_in,
                                                 bool mic_enabled) {
  const UserDeviceContextResult absent = {kUserDeviceNotConnected, false, 0};
  if (user_index >= 4 || !user_signed_in) {
    return absent;
  }
  switch (device_class) {
    case kUserDeviceClassHeadset:
      return absent;
    case kUserDeviceClassMic:
      if (!mic_enabled) {
        return absent;
      }
      return {0, true, kUserDeviceMicContext};
    default:
      return {0, true, user_index};
  }
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_USER_DEVICE_CONTEXT_H_
