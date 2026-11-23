/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XAUDIO_CHANGE_MASK_H_
#define XENIA_KERNEL_UTIL_XAUDIO_CHANGE_MASK_H_

#include <atomic>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// Máscara de mudança de volume por categoria (kernel 1888). O driver tem 8
// clientes. XAudioSetVoiceCategoryVolume (0x800C8DF8) soma (1 << categoria) à
// máscara dos 8 clientes, mesmo que o valor não tenha mudado.
// XAudioGetVoiceCategoryVolumeChangeMask (0x800C8D00) devolve a máscara do
// cliente e a zera; um cliente fora dos 8 dá 0x80070057.
class VoiceCategoryChangeMask {
 public:
  static constexpr uint32_t kClients = 8;
  static constexpr uint32_t kCategories = 32;
  static constexpr uint32_t kInvalid = 0x80070057;

  // false se a categoria é inválida.
  bool Mark(uint32_t category) {
    if (category >= kCategories) return false;
    for (auto& mask : masks_) mask.fetch_or(1u << category);
    return true;
  }

  // false se o cliente é inválido (a saída não é tocada).
  bool Take(uint32_t client, uint32_t* out) {
    if (client >= kClients) return false;
    *out = masks_[client].exchange(0);
    return true;
  }

 private:
  std::atomic<uint32_t> masks_[kClients] = {};
};

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XAUDIO_CHANGE_MASK_H_
