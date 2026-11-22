#ifndef XECRYPT_RSA_H_
#define XECRYPT_RSA_H_

#include <cstdint>
#include <cstring>
#include <vector>

#include "third_party/mbedtls/include/mbedtls/bignum.h"

// Performs RSA public-key encryption/decryption matching
// XeCryptBnQwNeRsaPubCrypt. All buffers use the Xbox 360 layout: big-endian
// uint64 limbs in little-endian limb order.
//
// qw_a:    input data (num_qwords * 8 bytes)
// qw_b:    output buffer (num_qwords * 8 bytes)
// modulus: RSA modulus following the XECRYPT_RSA header (num_qwords * 8 bytes)
// num_qwords: number of 64-bit limbs
// exponent:   public exponent
//
// Returns 1 on success, 0 on failure.
inline uint32_t XeCryptBnQwNeRsaPubCrypt(const uint8_t* qw_a, uint8_t* qw_b,
                                         const uint8_t* modulus,
                                         uint32_t num_qwords,
                                         uint32_t exponent) {
  // Reject keys below 512 bits (8 qwords) to match original BCrypt behavior.
  if (num_qwords < 8) {
    return 0;
  }

  uint32_t modulus_size = num_qwords * 8;

  auto input_be = std::vector<uint8_t>(modulus_size);
  auto mod_be = std::vector<uint8_t>(modulus_size);

  // Reverse qword order to produce big-endian byte arrays
  for (uint32_t i = 0; i < num_qwords; i++) {
    std::memcpy(&input_be[i * 8], &qw_a[(num_qwords - 1 - i) * 8], 8);
    std::memcpy(&mod_be[i * 8], &modulus[(num_qwords - 1 - i) * 8], 8);
  }

  mbedtls_mpi base, exp, mod, result;
  mbedtls_mpi_init(&base);
  mbedtls_mpi_init(&exp);
  mbedtls_mpi_init(&mod);
  mbedtls_mpi_init(&result);
  auto result_be = std::vector<uint8_t>(modulus_size);
  const bool valid =
      !mbedtls_mpi_read_binary(&base, input_be.data(), modulus_size) &&
      !mbedtls_mpi_read_binary(&mod, mod_be.data(), modulus_size) &&
      !mbedtls_mpi_lset(&exp, exponent) &&
      !mbedtls_mpi_exp_mod(&result, &base, &exp, &mod, nullptr) &&
      !mbedtls_mpi_write_binary(&result, result_be.data(), modulus_size);
  mbedtls_mpi_free(&base);
  mbedtls_mpi_free(&exp);
  mbedtls_mpi_free(&mod);
  mbedtls_mpi_free(&result);
  if (!valid) {
    return 0;
  }

  // Convert back to Xbox format: reverse qword order
  for (uint32_t i = 0; i < num_qwords; i++) {
    std::memcpy(&qw_b[i * 8], &result_be[(num_qwords - 1 - i) * 8], 8);
  }

  return 1;
}

// RSA private operation with the Chinese remainder theorem, as the 1888 kernel
// does it (XeCryptBnQwNeRsaPrvCrypt 0x800C1478, which hands over to 0x800C0D30).
// The key is the XECRYPT_RSA header (0x10 bytes), the modulus (|size| qwords),
// then p, q, dp, dq and u, each |size| / 2 qwords (the same limb layout as
// above); u is q^-1 mod p. The input and the output are 2 * (|size| / 2)
// qwords. With m1 = (in mod p)^dp mod p and m2 = (in mod q)^dq mod q the
// result is m2 + q * ((m1 - m2) * u mod p). 0 for more than 32 qwords per prime
// (the kernel's own limit) or a zero prime, 1 on success.
inline void XeCryptXboxLimbsToMpi(mbedtls_mpi* out, const uint8_t* limbs,
                                  uint32_t num_qwords, bool* ok) {
  std::vector<uint8_t> be(num_qwords * 8);
  for (uint32_t i = 0; i < num_qwords; i++) {
    std::memcpy(&be[i * 8], &limbs[(num_qwords - 1 - i) * 8], 8);
  }
  if (mbedtls_mpi_read_binary(out, be.data(), be.size())) {
    *ok = false;
  }
}

inline uint32_t XeCryptBnQwNeRsaPrvCrypt(const uint8_t* qw_a, uint8_t* qw_b,
                                         const uint8_t* key,
                                         uint32_t num_qwords) {
  const uint32_t half = num_qwords >> 1;
  if (half == 0 || half > 32) {
    return 0;
  }
  const uint8_t* p_limbs = key + (half + 1) * 16;
  const uint8_t* q_limbs = p_limbs + half * 8;
  const uint8_t* dp_limbs = q_limbs + half * 8;
  const uint8_t* dq_limbs = dp_limbs + half * 8;
  const uint8_t* u_limbs = dq_limbs + half * 8;

  mbedtls_mpi in, p, q, dp, dq, u, t, m1, m2, h;
  mbedtls_mpi* all[] = {&in, &p, &q, &dp, &dq, &u, &t, &m1, &m2, &h};
  for (auto* m : all) {
    mbedtls_mpi_init(m);
  }
  bool ok = true;
  XeCryptXboxLimbsToMpi(&in, qw_a, half * 2, &ok);
  XeCryptXboxLimbsToMpi(&p, p_limbs, half, &ok);
  XeCryptXboxLimbsToMpi(&q, q_limbs, half, &ok);
  XeCryptXboxLimbsToMpi(&dp, dp_limbs, half, &ok);
  XeCryptXboxLimbsToMpi(&dq, dq_limbs, half, &ok);
  XeCryptXboxLimbsToMpi(&u, u_limbs, half, &ok);
  ok = ok && mbedtls_mpi_cmp_int(&p, 0) > 0 && mbedtls_mpi_cmp_int(&q, 0) > 0;
  // m1 = (in mod p)^dp mod p, m2 = (in mod q)^dq mod q.
  ok = ok && !mbedtls_mpi_mod_mpi(&t, &in, &p) &&
       !mbedtls_mpi_exp_mod(&m1, &t, &dp, &p, nullptr) &&
       !mbedtls_mpi_mod_mpi(&t, &in, &q) &&
       !mbedtls_mpi_exp_mod(&m2, &t, &dq, &q, nullptr);
  // h = (m1 - m2) * u mod p, never negative; result = m2 + h * q.
  ok = ok && !mbedtls_mpi_sub_mpi(&t, &m1, &m2) &&
       !mbedtls_mpi_mod_mpi(&h, &t, &p) && !mbedtls_mpi_mul_mpi(&t, &h, &u) &&
       !mbedtls_mpi_mod_mpi(&h, &t, &p) && !mbedtls_mpi_mul_mpi(&t, &h, &q) &&
       !mbedtls_mpi_add_mpi(&t, &t, &m2);
  std::vector<uint8_t> result_be(half * 16);
  ok = ok && !mbedtls_mpi_write_binary(&t, result_be.data(), result_be.size());
  for (auto* m : all) {
    mbedtls_mpi_free(m);
  }
  if (!ok) {
    return 0;
  }
  for (uint32_t i = 0; i < half * 2; i++) {
    std::memcpy(&qw_b[i * 8], &result_be[(half * 2 - 1 - i) * 8], 8);
  }
  return 1;
}

#endif  // XECRYPT_RSA_H_
