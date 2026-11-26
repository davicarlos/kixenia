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
// (tipo do processo atual != 1) == G, onde G (dword em 0x80188048, 0 na imagem)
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

// O kernel 17559 só reconhece o dispositivo de voz do slot (+0) pelos nibbles
// altos 1, 2, 4, 7 e 9 (XVoicedHeadsetPresent 0x80101C50..8C,
// XVoicedSubmitPacket 0x80102068..A0).
inline bool VoiceDeviceKnown(uint32_t device) {
  switch (device >> 28) {
    case 1: case 2: case 4: case 7: case 9:
      return true;
    default:
      return false;
  }
}

// XamVoiceSubmitPacket -> XVoicedSubmitPacket (kernel 0x80102048): sem
// dispositivo reconhecido ou pronto devolve 0xD000009D (0x8010221C) sem tocar
// no pacote; com dispositivo e sem nó livre, 0x800700AA (0x801021AC); senão
// enfileira e devolve 0.
constexpr uint32_t kVoiceDeviceNotConnected = 0xD000009D;
constexpr uint32_t kVoiceErrorBusy = 0x800700AA;

inline uint32_t VoiceSubmitStatus(uint32_t device, bool device_ready,
                                  bool free_list_empty) {
  if (!VoiceDeviceKnown(device) || !device_ready) {
    return kVoiceDeviceNotConnected;
  }
  return free_list_empty ? kVoiceErrorBusy : 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XVOICED_ACTIVE_H_
