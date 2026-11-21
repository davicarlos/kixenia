/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_XBOXKRNL_XECRYPT_ROTSUM_H_
#define XENIA_KERNEL_XBOXKRNL_XECRYPT_ROTSUM_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "third_party/mbedtls/include/mbedtls/sha1.h"

namespace xe {
namespace kernel {
namespace xboxkrnl {

// XeCryptRotSum and XeCryptRotSumSha, read in the real kernel (build 1888,
// XeCryptRotSumSha at 0x800C3A80, its accumulator right before it) and in the
// 4BL of the boot chain, where it was checked against a hash the 4BL keeps: the
// 5BL's integrity hash it computes on the decrypted image comes out the same.
//
// Four 64 bit accumulators, s0..s3, start at 0. For each big endian qword v of
// the input (the input is taken in whole qwords: length >> 3):
//
//   r8 = v + s1;      carry = r8 < v
//   s3 = s3 - v;      s0 += carry;       flag = s3 > v   (s3 after the sub)
//   s1 = rotl64(r8, 29);  s2 -= flag;    s3 = rotl64(s3, 31)
//
// XeCryptRotSumSha(in1, len1, in2, len2, out, out_len) sums in1 and then in2 into
// the same accumulators, and gives the first out_len bytes (at most 20) of
//   SHA1( sum || sum || in1 || in2 || ~sum || ~sum )
// with sum as the four accumulators, big endian (32 bytes), and the SHA over
// all of len1 and len2 bytes, not only the whole qwords.
inline uint64_t RotSumRotl(uint64_t x, int n) {
  return (x << n) | (x >> (64 - n));
}

inline void RotSumAccumulate(uint64_t s[4], const uint8_t* data,
                             size_t length) {
  for (size_t i = 0; i + 8 <= length; i += 8) {
    uint64_t v = 0;
    for (int k = 0; k < 8; ++k) {
      v = (v << 8) | data[i + k];
    }
    const uint64_t r8 = v + s[1];
    const uint64_t carry = r8 < v ? 1 : 0;
    s[3] = s[3] - v;
    s[0] += carry;
    const uint64_t flag = s[3] > v ? 1 : 0;
    s[1] = RotSumRotl(r8, 29);
    s[2] -= flag;
    s[3] = RotSumRotl(s[3], 31);
  }
}

inline void RotSumToBytes(const uint64_t s[4], bool inverted, uint8_t out[32]) {
  for (int i = 0; i < 4; ++i) {
    const uint64_t v = inverted ? ~s[i] : s[i];
    for (int k = 0; k < 8; ++k) {
      out[i * 8 + k] = uint8_t(v >> (56 - 8 * k));
    }
  }
}

inline void XeCryptRotSumSha(const uint8_t* in1, uint32_t len1,
                             const uint8_t* in2, uint32_t len2, uint8_t* out,
                             uint32_t out_len) {
  uint64_t s[4] = {0, 0, 0, 0};
  if (in1) RotSumAccumulate(s, in1, len1 & ~7u);
  if (in2) RotSumAccumulate(s, in2, len2 & ~7u);
  uint8_t sum[32], inverted[32];
  RotSumToBytes(s, false, sum);
  RotSumToBytes(s, true, inverted);
  mbedtls_sha1_context ctx;
  mbedtls_sha1_init(&ctx);
  mbedtls_sha1_starts(&ctx);
  mbedtls_sha1_update(&ctx, sum, 32);
  mbedtls_sha1_update(&ctx, sum, 32);
  if (in1 && len1) mbedtls_sha1_update(&ctx, in1, len1);
  if (in2 && len2) mbedtls_sha1_update(&ctx, in2, len2);
  mbedtls_sha1_update(&ctx, inverted, 32);
  mbedtls_sha1_update(&ctx, inverted, 32);
  uint8_t digest[20];
  mbedtls_sha1_finish(&ctx, digest);
  mbedtls_sha1_free(&ctx);
  if (out && out_len) {
    std::memcpy(out, digest, std::min<uint32_t>(out_len, sizeof(digest)));
  }
}

}  // namespace xboxkrnl
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_XBOXKRNL_XECRYPT_ROTSUM_H_
