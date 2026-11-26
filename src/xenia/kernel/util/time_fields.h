/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_TIME_FIELDS_H_
#define XENIA_KERNEL_UTIL_TIME_FIELDS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// RtlTimeToTimeFields / RtlTimeFieldsToTime (kernel 17559, 0x800898E8 e
// 0x80089A58) calculam direto sobre unidades de 100 ns desde 1601-01-01.
// Passar pelo std::chrono::system_clock (ns em int64 na libstdc++) só cobre
// 1678..2262 e estragava FILETIME 0 e durações curtas.
struct TimeFields {
  uint16_t year, month, day, hour, minute, second, milliseconds, weekday;
};

constexpr uint64_t kTicksPerMs = 10000;
constexpr uint64_t kTicksPerSecond = 1000 * kTicksPerMs;
constexpr uint64_t kTicksPerDay = 86400 * kTicksPerSecond;
// Dias de 1601-01-01 até 1970-01-01.
constexpr int64_t kDays1601To1970 = 134774;

// Algoritmos de H. Hinnant (dias relativos a 1970-01-01).
inline int64_t DaysFromCivil(int64_t y, uint32_t m, uint32_t d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const uint32_t yoe = static_cast<uint32_t>(y - era * 400);
  const uint32_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

inline void CivilFromDays(int64_t z, int64_t& y, uint32_t& m, uint32_t& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const uint32_t doe = static_cast<uint32_t>(z - era * 146097);
  const uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const uint32_t mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = static_cast<int64_t>(yoe) + era * 400 + (m <= 2);
}

inline bool IsLeapYear(uint32_t y) {
  return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

inline uint32_t DaysInMonth(uint32_t y, uint32_t m) {
  static constexpr uint8_t kDays[12] = {31, 28, 31, 30, 31, 30,
                                        31, 31, 30, 31, 30, 31};
  return m == 2 && IsLeapYear(y) ? 29 : kDays[m - 1];
}

inline TimeFields TimeToFields(uint64_t time) {
  const uint64_t days = time / kTicksPerDay;
  uint64_t rem = time % kTicksPerDay;
  TimeFields f = {};
  int64_t y;
  uint32_t m, d;
  CivilFromDays(static_cast<int64_t>(days) - kDays1601To1970, y, m, d);
  f.year = static_cast<uint16_t>(y);
  f.month = static_cast<uint16_t>(m);
  f.day = static_cast<uint16_t>(d);
  f.hour = static_cast<uint16_t>(rem / (3600 * kTicksPerSecond));
  rem %= 3600 * kTicksPerSecond;
  f.minute = static_cast<uint16_t>(rem / (60 * kTicksPerSecond));
  rem %= 60 * kTicksPerSecond;
  f.second = static_cast<uint16_t>(rem / kTicksPerSecond);
  rem %= kTicksPerSecond;
  f.milliseconds = static_cast<uint16_t>(rem / kTicksPerMs);
  // 1601-01-01 foi segunda-feira (domingo = 0).
  f.weekday = static_cast<uint16_t>((days + 1) % 7);
  return f;
}

// false: campos inválidos (o kernel devolve FALSE e não escreve o tempo).
inline bool FieldsToTime(const TimeFields& f, uint64_t& time) {
  if (f.year < 1601 || f.month < 1 || f.month > 12 || f.day < 1 ||
      f.hour > 23 || f.minute > 59 || f.second > 59 ||
      f.milliseconds > 999 || f.day > DaysInMonth(f.year, f.month)) {
    return false;
  }
  const int64_t days = DaysFromCivil(f.year, f.month, f.day) + kDays1601To1970;
  time = static_cast<uint64_t>(days) * kTicksPerDay +
         ((uint64_t(f.hour) * 60 + f.minute) * 60 + f.second) *
             kTicksPerSecond +
         uint64_t(f.milliseconds) * kTicksPerMs;
  return true;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_TIME_FIELDS_H_
