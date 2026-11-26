/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XCONFIG_GET_PLAN_H_
#define XENIA_KERNEL_UTIL_XCONFIG_GET_PLAN_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// ExGetXConfigSetting(categoria, setting, buffer, tamanho, &necessário)
// (kernel 17559, 0x80065700 -> 0x800655A0):
//   1. categoria >= 12: 0xC00000EF;
//   2. setting além da tabela da categoria: 0xC00000F0 (o emulador não tem a
//      tabela do console, então não confere);
//   3. buffer nulo exige tamanho 0 e &necessário não nulo, senão 0xC00000F1;
//   4. grava *necessário (se não nulo) ANTES de comparar;
//   5. tamanho (s16) menor que o do setting: 0xC0000023, inclusive a consulta
//      de tamanho com buffer nulo;
//   6. copia o valor e devolve 0.
constexpr uint32_t kXConfigCategoryCount = 12;
constexpr uint32_t kXConfigInvalidCategory = 0xC00000EF;
constexpr uint32_t kXConfigInvalidBuffer = 0xC00000F1;
constexpr uint32_t kXConfigBufferTooSmall = 0xC0000023;

struct XConfigGetPlan {
  uint32_t status;
  bool write_required;
  bool copy;
};

inline XConfigGetPlan PlanXConfigGet(uint32_t category, bool buffer_present,
                                     uint16_t buffer_size,
                                     bool required_present,
                                     uint16_t setting_size) {
  if ((category & 0xFFFF) >= kXConfigCategoryCount) {
    return {kXConfigInvalidCategory, false, false};
  }
  if (!buffer_present && (buffer_size != 0 || !required_present)) {
    return {kXConfigInvalidBuffer, false, false};
  }
  if (static_cast<int16_t>(buffer_size) <
      static_cast<int16_t>(setting_size)) {
    return {kXConfigBufferTooSmall, required_present, false};
  }
  return {0, required_present, true};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XCONFIG_GET_PLAN_H_
