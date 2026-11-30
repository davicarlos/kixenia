/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/base/title_order.h"

#include <cstdint>

namespace xe {

namespace {

// Decodes one UTF-8 code point at |i|, advancing it. Malformed bytes come
// back as themselves, one at a time.
char32_t NextCodePoint(std::string_view s, size_t& i) {
  const auto b0 = uint8_t(s[i]);
  size_t len = b0 < 0x80 ? 1 : (b0 >> 5) == 0x6 ? 2 : (b0 >> 4) == 0xE ? 3
               : (b0 >> 3) == 0x1E                 ? 4
                                                   : 0;
  if (len == 0 || i + len > s.size()) {
    ++i;
    return b0;
  }
  char32_t cp = len == 1 ? b0 : len == 2 ? (b0 & 0x1F) : len == 3 ? (b0 & 0x0F)
                                                                  : (b0 & 0x07);
  for (size_t k = 1; k < len; ++k) {
    const auto b = uint8_t(s[i + k]);
    if ((b & 0xC0) != 0x80) {
      ++i;
      return b0;
    }
    cp = (cp << 6) | (b & 0x3F);
  }
  i += len;
  return cp;
}

void AppendUtf8(std::string& out, char32_t cp) {
  if (cp < 0x80) {
    out += char(cp);
  } else if (cp < 0x800) {
    out += char(0xC0 | (cp >> 6));
    out += char(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += char(0xE0 | (cp >> 12));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
  } else {
    out += char(0xF0 | (cp >> 18));
    out += char(0x80 | ((cp >> 12) & 0x3F));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
  }
}

// The unaccented lowercase letters of U+00C0..U+017F (Latin-1 Supplement
// letters and Latin Extended-A), '\0' where there is no plain one.
constexpr char kLatinFold[] =
    // C0-DF: ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖ×ØÙÚÛÜÝÞß
    "aaaaaaaceeeeiiiidnooooo\0ouuuuy\0s"
    // E0-FF: àáâãäåæçèéêëìíîïðñòóôõö÷øùúûüýþÿ
    "aaaaaaaceeeeiiiidnooooo\0ouuuuy\0y"
    // 100-17F: ĀāĂăĄąĆćĈĉĊċČčĎďĐđĒēĔĕĖėĘęĚěĜĝĞğĠġĢģĤĥĦħĨĩĪīĬĭĮįİı
    //          ĲĳĴĵĶķĸĹĺĻļĽľĿŀŁłŃńŅņŇňŉŊŋŌōŎŏŐőŒœŔŕŖŗŘřŚśŜŝŞşŠš
    //          ŢţŤťŦŧŨũŪūŬŭŮůŰűŲųŴŵŶŷŸŹźŻżŽžſ
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiii"
    "\0\0jjkkkllllllllllnnnnnnnnnoooooo\0\0rrrrrrssssssss"
    "ttttttuuuuuuuuuuuuwwyyyzzzzzzs";
static_assert(sizeof(kLatinFold) - 1 == 0x180 - 0xC0, "fold table size");

// Lowercase ASCII for Latin letters with or without accents; 0 for
// separators; the code point itself for the rest.
char32_t Fold(char32_t cp) {
  if (cp >= 'A' && cp <= 'Z') {
    return cp - 'A' + 'a';
  }
  if ((cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9')) {
    return cp;
  }
  if (cp >= 0xC0 && cp < 0x180) {
    const char c = kLatinFold[cp - 0xC0];
    if (c) {
      return char32_t(c);
    }
    switch (cp) {
      case 0xC6:  // Æ
      case 0xE6:
        return 'a';
      case 0xDF:  // ß
        return 's';
      case 0x152:  // Œ
      case 0x153:
        return 'o';
      default:
        break;
    }
  }
  if (cp < 0x80 || (cp >= 0x80 && cp < 0xC0) || cp == 0xD7 || cp == 0xF7 ||
      (cp >= 0x2000 && cp < 0x2070) || (cp >= 0x2100 && cp < 0x2150)) {
    // ASCII and Latin-1 punctuation (® included), ×, ÷, general punctuation
    // (dashes, curly quotes) and letterlike symbols (™): word separators.
    return 0;
  }
  return cp;
}

bool IsDigit(char c) { return c >= '0' && c <= '9'; }

}  // namespace

std::string TitleSortKey(std::string_view utf8_title) {
  // Fold, keeping single spaces between words.
  std::string folded;
  folded.reserve(utf8_title.size());
  bool pending_space = false;
  for (size_t i = 0; i < utf8_title.size();) {
    const char32_t raw = NextCodePoint(utf8_title, i);
    const char32_t cp = Fold(raw);
    if (!cp) {
      // Only a real space ends an article: "A-Train" keeps its A.
      pending_space = !folded.empty() && folded.back() != '\x01';
      if (raw == ' ' && folded.size() <= 3 &&
          (folded == "the" || folded == "a" || folded == "an")) {
        // Skipped only when something follows; checked below.
        folded += '\x01';
        pending_space = false;
      }
      continue;
    }
    if (pending_space) {
      folded += ' ';
      pending_space = false;
    }
    AppendUtf8(folded, cp);
  }
  const size_t mark = folded.find('\x01');
  if (mark != std::string::npos) {
    if (mark + 1 < folded.size()) {
      folded.erase(0, mark + 1);
    } else {
      folded.erase(mark);  // "The" on its own stays "the"
    }
  }
  return folded;
}

int CompareTitles(std::string_view a, std::string_view b) {
  const std::string ka = TitleSortKey(a);
  const std::string kb = TitleSortKey(b);
  size_t i = 0, j = 0;
  while (i < ka.size() && j < kb.size()) {
    if (IsDigit(ka[i]) && IsDigit(kb[j])) {
      // Whole runs of digits by value: skip leading zeros, then the longer
      // run is the bigger number, else the first differing digit decides.
      size_t ei = i, ej = j;
      while (ei < ka.size() && IsDigit(ka[ei])) ++ei;
      while (ej < kb.size() && IsDigit(kb[ej])) ++ej;
      size_t si = i, sj = j;
      while (si + 1 < ei && ka[si] == '0') ++si;
      while (sj + 1 < ej && kb[sj] == '0') ++sj;
      if (ei - si != ej - sj) {
        return ei - si < ej - sj ? -1 : 1;
      }
      const int c = ka.compare(si, ei - si, kb, sj, ej - sj);
      if (c) {
        return c < 0 ? -1 : 1;
      }
      i = ei;
      j = ej;
      continue;
    }
    if (ka[i] != kb[j]) {
      return uint8_t(ka[i]) < uint8_t(kb[j]) ? -1 : 1;
    }
    ++i;
    ++j;
  }
  if (i < ka.size() || j < kb.size()) {
    return i < ka.size() ? 1 : -1;
  }
  const int c = a.compare(b);
  return c < 0 ? -1 : c > 0 ? 1 : 0;
}

}  // namespace xe
