/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_VALIDATE_COUNTRY_H_
#define XENIA_KERNEL_UTIL_VALIDATE_COUNTRY_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// xam 17559, XamValidateCountry (0x816A18C8), which XamGetCountry
// (0x816A1C20) applies to the user's country setting: 1..111 stand, anything
// else is picked from the game region, and in region 0x02xx other than 0x201
// from the language. `language` is only called there.
template <typename Language>
uint8_t ValidateCountry(uint8_t country, uint32_t game_region,
                        Language language) {
  if (country >= 1 && country <= 111) {
    return country;
  }
  switch ((game_region >> 8) & 0xFF) {
    case 1:
      if (game_region == 0x101) {
        return 53;
      }
      return game_region == 0x102 ? 20 : 56;
    case 2:
      if (game_region == 0x201) {
        return 6;
      }
      switch (language()) {
        case 3:
          return 24;
        case 4:
          return 34;
        case 5:
          return 31;
        case 6:
          return 50;
        case 9:
          return 84;
        case 11:
          return 82;
        case 12:
          return 88;
        default:
          return 35;
      }
    default:
      return 103;
  }
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_VALIDATE_COUNTRY_H_
