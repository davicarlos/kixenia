/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_CONTEXT_CAPTURE_H_
#define XENIA_KERNEL_UTIL_CONTEXT_CAPTURE_H_

#include <cstddef>
#include <cstring>
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// The PowerPC CONTEXT that RtlCaptureContext fills. Its layout was read in
// the real kernel (build 1888: KeContextFromKframes 0x8005BB20 and
// KeContextToKframes 0x8005BC50, and the 2624 byte copies of it in
// RtlDispatchException and RtlUnwind2), which replaces the earlier guess that
// only knew the part up to the xer. Big endian, 0xA40 bytes:
//
//   0x000 ContextFlags   CONTROL 1, FLOATING_POINT 2, INTEGER 4, VECTOR 0x10
//   0x004 Msr  0x008 Iar  0x00C Lr (32 bits each)   0x010 Ctr (64 bits)
//   0x018 Gpr[32] (64 bits each)   0x118 Cr   0x11C Xer
//   0x120 Fpscr (64 bits, the register in the low word)   0x128 Fpr[32] (doubles)
//   0x228 a word of the thread's mode, ignored on restore   0x230 Vscr (16 bytes)
//   0x240 Vr[128] (16 bytes each, VMX128 included)
//
// RtlCaptureContext itself is five instructions in the kernel: it stores
// ContextFlags = 0x17 and traps (sc with r0 = -1); the kernel fills the rest.
namespace context_layout {
constexpr size_t kFlags = 0x0;
constexpr size_t kMsr = 0x4;
constexpr size_t kIar = 0x8;
constexpr size_t kLr = 0xC;
constexpr size_t kCtr = 0x10;
constexpr size_t kGpr = 0x18;
constexpr size_t kCr = 0x118;
constexpr size_t kXer = 0x11C;
constexpr size_t kFpscr = 0x120;
constexpr size_t kFpr = 0x128;
constexpr size_t kModeWord = 0x228;
constexpr size_t kVscr = 0x230;
constexpr size_t kVr = 0x240;
// The whole structure.
constexpr size_t kSize = 0xA40;
// What the flags of a full capture say is there.
constexpr uint32_t kCaptureFlags = 0x1 | 0x2 | 0x4 | 0x10;
}  // namespace context_layout

struct CapturedContext {
  uint32_t flags;
  uint32_t msr;
  uint32_t iar;
  uint32_t lr;
  uint64_t ctr;
  uint64_t r[32];
  uint32_t cr;
  uint32_t xer;
  uint64_t fpscr;
  uint64_t fpr[32];  // the bits of each double
  uint32_t mode_word;
  // As they lie in guest memory, byte for byte.
  uint8_t vscr[16];
  uint8_t vr[128][16];
};

namespace context_detail {
inline void Put32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24);
  p[1] = uint8_t(v >> 16);
  p[2] = uint8_t(v >> 8);
  p[3] = uint8_t(v);
}
inline void Put64(uint8_t* p, uint64_t v) {
  Put32(p, uint32_t(v >> 32));
  Put32(p + 4, uint32_t(v));
}
}  // namespace context_detail

// Writes the whole CONTEXT (context_layout::kSize bytes) at |out|, with the
// padding word at 0x22C as 0.
inline void WriteCapturedContext(uint8_t* out, const CapturedContext& c) {
  using namespace context_detail;
  Put32(out + context_layout::kFlags, c.flags);
  Put32(out + context_layout::kMsr, c.msr);
  Put32(out + context_layout::kIar, c.iar);
  Put32(out + context_layout::kLr, c.lr);
  Put64(out + context_layout::kCtr, c.ctr);
  for (size_t i = 0; i < 32; ++i) {
    Put64(out + context_layout::kGpr + i * 8, c.r[i]);
  }
  Put32(out + context_layout::kCr, c.cr);
  Put32(out + context_layout::kXer, c.xer);
  Put64(out + context_layout::kFpscr, c.fpscr);
  for (size_t i = 0; i < 32; ++i) {
    Put64(out + context_layout::kFpr + i * 8, c.fpr[i]);
  }
  Put32(out + context_layout::kModeWord, c.mode_word);
  Put32(out + context_layout::kModeWord + 4, 0);
  std::memcpy(out + context_layout::kVscr, c.vscr, 16);
  for (size_t i = 0; i < 128; ++i) {
    std::memcpy(out + context_layout::kVr + i * 16, c.vr[i], 16);
  }
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_CONTEXT_CAPTURE_H_
