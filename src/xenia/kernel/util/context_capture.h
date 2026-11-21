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
#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// The first part of the PowerPC CONTEXT that RtlCaptureContext fills, as a
// guest wants it in memory (big endian). The offsets are the ones
// xboxkrnl_usermode.cc reads and writes a CONTEXT with; the widths too: the
// msr, iar, lr, cr and xer are 32 bits, the ctr and the registers 64. The FPSCR,
// the floating point registers and the vector ones that come after are not
// known and are left as they were.
namespace context_layout {
constexpr size_t kFlags = 0x0;
constexpr size_t kMsr = 0x4;
constexpr size_t kIar = 0x8;
constexpr size_t kLr = 0xC;
constexpr size_t kCtr = 0x10;
constexpr size_t kGpr = 0x18;
constexpr size_t kCr = 0x118;
constexpr size_t kXer = 0x11C;
// Bytes written: up to and including the xer.
constexpr size_t kFilledSize = 0x120;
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

// Writes the first kFilledSize bytes of a CONTEXT at |out|.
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
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_CONTEXT_CAPTURE_H_
