/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XVOICED_ACTIVE_H_
#define XENIA_KERNEL_UTIL_XVOICED_ACTIVE_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// XamVoiceIsActiveProcess (xam 17559 0x816FB4D0) só salta para
// XVoicedIsActiveProcess do kernel (17559 0x80101DE8): devolve
// (tipo do processo atual != 1) == G, onde G (byte em 0x80188048, 0 na imagem)
// só é gravado por XVoicedActivate (0x80101DC8), que o xam chama no chat de
// sistema/party. Sem party, um título (tipo 1) recebe 1.
inline bool XVoicedIsActiveProcess(uint32_t process_type,
                                   bool voiced_activated) {
  return (process_type != 1) == voiced_activated;
}

// XamVoiceCreate(usuário, max_pacotes, &voz) (xam 17559, 0x816FC098): usa o
// slot de 56 bytes usuário + 4 * (tipo do processo != 1) da tabela 0x81AACA28
// (0x816FC0BC..E8), zera-o, aloca max_pacotes * 16 bytes (max > 0x0FFFFFFF
// vira falha) e grava o ponteiro do slot em *voz, devolvendo 0; sem memória
// grava 0 e devolve 0x8007000E (0x816FC140..48). O usuário não é validado.
constexpr uint32_t kVoiceSlotSize = 56;
constexpr uint32_t kVoiceSlotCount = 8;
constexpr uint32_t kVoicePacketSize = 16;
constexpr uint32_t kVoiceErrorOutOfMemory = 0x8007000E;

inline uint32_t VoiceSlotIndex(uint32_t user_index, uint32_t process_type) {
  return user_index + (process_type != 1 ? 4u : 0u);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XVOICED_ACTIVE_H_
