/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_BASE_TITLE_ORDER_H_
#define XENIA_BASE_TITLE_ORDER_H_

#include <string>
#include <string_view>

namespace xe {

// Alphabetical order for game titles, the way a person files them:
//  - case and Latin accents don't count ("Épico" files with "epico");
//  - a leading "The", "A" or "An" followed by a space is skipped
//    ("The King of Fighters" files under K);
//  - punctuation separates words like a space ("Dance! It's" is
//    "dance it s");
//  - numbers compare by value ("Just Dance 4" before "Just Dance 2014").
// Characters outside Latin sort after it, by code point.

// The text titles are compared by, before number handling; equal keys mean
// the titles file in the same place.
std::string TitleSortKey(std::string_view utf8_title);

// <0, 0 or >0 as |a| files before, with or after |b|. Titles that file in
// the same place fall back to comparing the raw text, so only identical
// strings compare equal.
int CompareTitles(std::string_view a, std::string_view b);

inline bool TitleLess(std::string_view a, std::string_view b) {
  return CompareTitles(a, b) < 0;
}

}  // namespace xe

#endif  // XENIA_BASE_TITLE_ORDER_H_
