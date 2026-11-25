/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_VIDEO_FLAGS_H_
#define XENIA_KERNEL_UTIL_VIDEO_FLAGS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// VdQueryVideoFlags, conferido no kernel 1888 (0x80095030):
//   base = cfg_ok ? ((cfg >> 16) & 0x7F) & ~0x20 : 0
//   cfg = XCONFIG_USER_VIDEO_FLAGS (categoria 3, configuração 10)
//   largura >= 1920 -> |= 4; largura >= 1024 -> |= 2; widescreen -> |= 1
inline uint32_t ComputeVideoFlags(bool cfg_ok, uint32_t cfg, uint32_t width,
                                  bool widescreen) {
  uint32_t flags = cfg_ok ? (((cfg >> 16) & 0x7Fu) & ~0x20u) : 0u;
  if (width >= 1920) flags |= 4;
  if (width >= 1024) flags |= 2;
  if (widescreen) flags |= 1;
  return flags;
}

// Modos nativamente largos do kernel 17559 (tabela de 10 pares u16 em
// 0x80044020). VdQueryVideoMode (0x800C6BB0) procura (largura, altura) nela:
// se está, is_widescreen = 1 e +0x20 = 1 (0x800C6C6C/70); se não,
// is_widescreen = bit 16 da configuração de vídeo e +0x20 = 3 (0x800C6CA0/A4).
// (Com o global 0x80183A04 == 0 e largura 704 o kernel procura 720.)
inline bool IsWideVideoMode(uint32_t width, uint32_t height) {
  static constexpr uint16_t kWideModes[][2] = {
      {848, 480},   {1280, 720},  {1280, 768},  {1280, 1470}, {1440, 900},
      {1680, 1050}, {1920, 540},  {1920, 1080}, {1920, 2205}, {1360, 768}};
  for (const auto& mode : kWideModes) {
    if (mode[0] == width && mode[1] == height) {
      return true;
    }
  }
  return false;
}

inline uint32_t VideoModeWidescreenFlag(uint32_t width, uint32_t height) {
  return IsWideVideoMode(width, height) ? 1u : 3u;
}

inline bool VideoModeIsWidescreen(bool config_widescreen, uint32_t width,
                                  uint32_t height) {
  return IsWideVideoMode(width, height) || config_widescreen;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_VIDEO_FLAGS_H_
