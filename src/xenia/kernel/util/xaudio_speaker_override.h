/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XAUDIO_SPEAKER_OVERRIDE_H_
#define XENIA_KERNEL_UTIL_XAUDIO_SPEAKER_OVERRIDE_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// XAudioSetSpeakerConfig guarda a configuração sem o bit 0x40000000 (kernel
// 17559, 0x8012D0F8).
inline uint32_t SpeakerConfigStored(uint32_t config) {
  return config & ~0x40000000u;
}

// XAudioOverrideSpeakerConfig (kernel 17559, 0x8012D5F0): copia para a atual
// os bits 0x80000000 e 0x00010000 do argumento (rlwimi em 0x8012D60C/610); se
// nada muda devolve 1 sem gravar; senão passa (atual & ~0xC0010000) | arg (o
// argumento inteiro, 0x8012D624..2C) à rotina do Set, que devolve 0.
// Devolve o status; *stored recebe o valor guardado quando muda.
inline uint32_t SpeakerConfigOverride(uint32_t current, uint32_t arg,
                                      uint32_t* stored) {
  const uint32_t merged = (current & ~0x80010000u) | (arg & 0x80010000u);
  if (merged == current) {
    return 1;
  }
  *stored = SpeakerConfigStored((current & ~0xC0010000u) | arg);
  return 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XAUDIO_SPEAKER_OVERRIDE_H_
