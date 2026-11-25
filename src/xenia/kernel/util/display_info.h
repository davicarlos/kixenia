/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_DISPLAY_INFO_H_
#define XENIA_KERNEL_UTIL_DISPLAY_INFO_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// VdGetCurrentDisplayInformation (kernel 1888, 0x80093D18) só copia um cache
// de 0x58 bytes (0x800F0AE4). A troca de modo grava larguras, alturas,
// retângulo de origem e saída escalada; filtros e overscan ficam 0.
// VdInitializeScalerCommandBuffer (0x8009C5A0..0x8009C6BC) sobrescreve a parte
// do scaler a partir dos argumentos:
//   r3 = origem xy (x no alto, y no baixo), r4 = origem wh,
//   r6 = saída escalada wh, r7 = front buffer wh, r8/r10 = tipos de filtro,
//   10º argumento = bloco cujos campos +1312/+1304/+1316/+1308 viram o
//   overscan esquerdo/superior/direito/inferior (sth: 16 bits baixos).
//   Largura do front buffer = alinhada a 32; altura = par.
struct ScalerDisplayFields {
  uint16_t front_buffer_width;
  uint16_t front_buffer_height;
  uint32_t source_x1, source_y1, source_x2, source_y2;
  uint32_t scaled_output_width, scaled_output_height;
  uint32_t vertical_filter_type, horizontal_filter_type;
  uint16_t overscan_left, overscan_top, overscan_right, overscan_bottom;
};

struct ScalerOverscanWords {
  uint32_t at_1312, at_1304, at_1316, at_1308;
};

inline ScalerDisplayFields ScalerFieldsFromCommandBuffer(
    uint32_t source_xy, uint32_t source_wh, uint32_t scaled_output_wh,
    uint32_t front_buffer_wh, uint32_t vertical_filter_type,
    uint32_t horizontal_filter_type, const ScalerOverscanWords& overscan) {
  ScalerDisplayFields f{};
  f.front_buffer_width =
      static_cast<uint16_t>(((front_buffer_wh >> 16) + 31) & 0xFFE0u);
  f.front_buffer_height = static_cast<uint16_t>((front_buffer_wh + 1) & 0xFFFEu);
  f.source_x1 = source_xy >> 16;
  f.source_y1 = source_xy & 0xFFFFu;
  f.source_x2 = f.source_x1 + (source_wh >> 16);
  f.source_y2 = f.source_y1 + (source_wh & 0xFFFFu);
  f.scaled_output_width = scaled_output_wh >> 16;
  f.scaled_output_height = scaled_output_wh & 0xFFFFu;
  f.vertical_filter_type = vertical_filter_type;
  f.horizontal_filter_type = horizontal_filter_type;
  f.overscan_left = static_cast<uint16_t>(overscan.at_1312);
  f.overscan_top = static_cast<uint16_t>(overscan.at_1304);
  f.overscan_right = static_cast<uint16_t>(overscan.at_1316);
  f.overscan_bottom = static_cast<uint16_t>(overscan.at_1308);
  return f;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_DISPLAY_INFO_H_
