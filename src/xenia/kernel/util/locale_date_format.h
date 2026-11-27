/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_LOCALE_DATE_FORMAT_H_
#define XENIA_KERNEL_UTIL_LOCALE_DATE_FORMAT_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// xam 17559, XamGetLocaleDateFormat (0x816BEB70): the argument is a country
// (1..111). The byte table at 0x815F94E0, indexed by country - 1, picks a case
// of a switch whose targets give the format; R (the most common case), a
// country out of range or one the table leaves to the region takes the
// default for the game region: 0xFF -> 3, 0x101 -> 5, 0x102 -> 4, other -> 2.
constexpr uint8_t kDateFormatByRegion = 0xFF;

inline constexpr uint8_t kLocaleDateFormatTable[111] = {
#define R kDateFormatByRegion
    2, R, R, 2, 2, 1, R, 1, R, R, R, R, 0, R, R, 2,
    R, 2, 1, 4, 2, R, 1, 2, 2, R, R, R, R, R, 2, 1,
    R, 2, 2, R, 0, R, 0, R, R, 5, R, 1, 2, 2, R, R,
    R, 2, R, R, 5, R, R, 5, R, R, R, R, R, R, R, R,
    R, R, R, R, R, R, 2, R, R, 0, 2, 1, R, R, R, R,
    R, 5, R, 2, R, R, R, 2, 2, 5, 0, R, 1, R, R, R,
    R, R, 2, R, 4, R, 3, R, R, R, R, R, 5, R, 2,
#undef R
};

constexpr uint32_t DateFormatForRegion(uint32_t game_region) {
  switch (game_region) {
    case 0xFF:
      return 3;
    case 0x101:
      return 5;
    case 0x102:
      return 4;
    default:
      return 2;
  }
}

constexpr uint32_t LocaleDateFormat(uint32_t country, uint32_t game_region) {
  const uint32_t index = country - 1;
  if (index <= 110) {
    const uint8_t format = kLocaleDateFormatTable[index];
    if (format != kDateFormatByRegion) {
      return format;
    }
  }
  return DateFormatForRegion(game_region);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_LOCALE_DATE_FORMAT_H_
