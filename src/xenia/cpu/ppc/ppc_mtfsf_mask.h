/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_CPU_PPC_PPC_MTFSF_MASK_H_
#define XENIA_CPU_PPC_PPC_MTFSF_MASK_H_

#include <cstdint>

namespace xe {
namespace cpu {
namespace ppc {

// Expands the FM field of mtfsf, 8 bits, into a mask over the 32 bits of the
// FPSCR, 4 bits for each. FM is the number in the instruction, whose most
// significant bit (0x80, FM[0] in the PowerPC numbering) selects FPSCR field 0,
// the highest 4 bits (FX, FEX, VX, OX), and whose least significant bit (0x01,
// FM[7]) selects field 7, the lowest 4 bits, which hold the rounding mode. So
// bit j of FM selects the nibble at shift 4 * j. This used to test bit j ^ 7,
// which is the opposite nibble: mtfsf 1, fN, the usual way to set the rounding
// mode, wrote the status bits and left the rounding mode alone.
inline uint32_t ExpandMtfsfMask(uint32_t fm) {
  uint32_t mask = 0;
  for (int j = 0; j < 8; ++j) {
    if (fm & (1u << j)) {
      mask |= 0xFu << (4 * j);
    }
  }
  return mask;
}

}  // namespace ppc
}  // namespace cpu
}  // namespace xe

#endif  // XENIA_CPU_PPC_PPC_MTFSF_MASK_H_
