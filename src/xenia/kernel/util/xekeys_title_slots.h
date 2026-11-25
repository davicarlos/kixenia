/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XEKEYS_TITLE_SLOTS_H_
#define XENIA_KERNEL_UTIL_XEKEYS_TITLE_SLOTS_H_

#include <cstdint>
#include <cstring>

namespace xe {
namespace kernel {
namespace util {

// Status do hipervisor (17559) para XeKeysSetKey/XeKeysAesCbc.
constexpr uint32_t kXeKeysStatusSuccess = 0;
constexpr uint32_t kXeKeysStatusBadKeyId = 0xC8000001;
constexpr uint32_t kXeKeysStatusKeyNotAllowed = 0xC8000002;
constexpr uint32_t kXeKeysStatusBadSize = 0xC8000004;

constexpr uint32_t kXeKeysTitleSlotFirst = 0xE0;
constexpr uint32_t kXeKeysTitleSlotCount = 8;
constexpr uint32_t kXeKeysTitleSlotsReset = 0xF0;

inline bool IsXeKeysTitleSlot(uint32_t key_id) {
  return key_id >= kXeKeysTitleSlotFirst &&
         key_id < kXeKeysTitleSlotFirst + kXeKeysTitleSlotCount;
}

// Slots de chave de título 0xE0..0xE7 (hipervisor 17559, SetKey 0x7A90 ->
// 0x3B10): exigem 16 bytes (senão 0xC8000004); 0xF0 zera os 8 slots. No
// console o slot guarda um digest da chave com dados do próprio hipervisor
// (0x3B30..0x3BC8 e seguintes), irreproduzível aqui: este estado guarda a
// chave crua, um desvio declarado. Ids do key vault (< 0x39) não são
// graváveis aqui (vault só de leitura); os demais ids especiais (0x44, 0x46,
// 0x47, 0x4D, 0x1000..0x1FFF) não existem aqui.
class XeKeysTitleSlots {
 public:
  uint32_t SetKey(uint32_t key_id, const uint8_t* data, uint32_t size) {
    if (IsXeKeysTitleSlot(key_id)) {
      if (size != 16 || !data) {
        return kXeKeysStatusBadSize;
      }
      std::memcpy(slots_[key_id - kXeKeysTitleSlotFirst], data, 16);
      return kXeKeysStatusSuccess;
    }
    if (key_id == kXeKeysTitleSlotsReset) {
      std::memset(slots_, 0, sizeof(slots_));
      return kXeKeysStatusSuccess;
    }
    if (key_id < 0x39) {
      return kXeKeysStatusKeyNotAllowed;
    }
    return kXeKeysStatusBadKeyId;
  }

  // Chave AES de um slot de título; um slot nunca gravado vale zero.
  bool GetTitleKey(uint32_t key_id, uint8_t out[16]) const {
    if (!IsXeKeysTitleSlot(key_id)) {
      return false;
    }
    std::memcpy(out, slots_[key_id - kXeKeysTitleSlotFirst], 16);
    return true;
  }

 private:
  uint8_t slots_[kXeKeysTitleSlotCount][16] = {};
};

// Chaves do key vault com o bit AES (0x00400000) na tabela de propriedades do
// hipervisor 17559 (hv+0x10EC0): 0x17, 0x19, 0x1B e 0x1D..0x32.
inline bool IsXeKeysVaultAesKey(uint32_t key_id) {
  return key_id == 0x17 || key_id == 0x19 || key_id == 0x1B ||
         (key_id >= 0x1D && key_id <= 0x32);
}

// XeKeysAesCbc (hipervisor 0x55E0): tamanho que não é múltiplo de 16 dá
// 0xC8000004; sem feed é AES-ECB bloco a bloco, com feed é CBC atualizando o
// feed.
inline uint32_t XeKeysAesSizeStatus(uint32_t size) {
  return (size % 16) ? kXeKeysStatusBadSize : kXeKeysStatusSuccess;
}

// XeKeysQwNeRsaPrvCrypt (kernel 0x801091B0): só chaves com tamanho 0x1D0
// (RSA de 1024 bits, 0x80 bytes) ou 0x390 (2048 bits, 0x100 bytes); outras dão
// 0xC000000D. Devolve o tamanho do bloco ou 0.
inline uint32_t XeKeysRsaBlockSize(uint32_t key_size) {
  if (key_size == 0x1D0) return 0x80;
  if (key_size == 0x390) return 0x100;
  return 0;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XEKEYS_TITLE_SLOTS_H_
