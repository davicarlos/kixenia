#include "third_party/catch/include/catch.hpp"
#include "xenia/kernel/xboxkrnl/xecrypt_rsa.h"

namespace {

// Helper to build an XECRYPT_RSA-compatible blob in memory.
// Layout: [4 bytes size BE][4 bytes exponent BE][8 bytes pad][modulus limbs...]
std::vector<uint8_t> build_rsa_blob(uint32_t num_qwords, uint32_t exponent,
                                    const uint8_t* modulus_limbs) {
  std::vector<uint8_t> blob(0x10 + num_qwords * 8);
  // size (big-endian)
  blob[0] = (num_qwords >> 24) & 0xFF;
  blob[1] = (num_qwords >> 16) & 0xFF;
  blob[2] = (num_qwords >> 8) & 0xFF;
  blob[3] = num_qwords & 0xFF;
  // exponent (big-endian)
  blob[4] = (exponent >> 24) & 0xFF;
  blob[5] = (exponent >> 16) & 0xFF;
  blob[6] = (exponent >> 8) & 0xFF;
  blob[7] = exponent & 0xFF;
  // pad = 0
  // modulus data
  std::memcpy(blob.data() + 0x10, modulus_limbs, num_qwords * 8);
  return blob;
}

// Pirs public key modulus (32 qwords = 2048 bits), exponent = 3
static const uint8_t pirs_modulus[] = {
    0xE6, 0x3B, 0x32, 0xB2, 0x8D, 0x9E, 0x9E, 0xE7, 0x9D, 0xFC, 0x5C, 0x72,
    0x41, 0x94, 0x58, 0x47, 0xDE, 0x0D, 0x18, 0x40, 0x72, 0xD6, 0xE3, 0x46,
    0x8E, 0xBA, 0x8E, 0xBC, 0x1A, 0x90, 0xAC, 0x20, 0xBA, 0x03, 0x85, 0xB5,
    0x1A, 0x3E, 0x25, 0xF9, 0xA6, 0x58, 0xEB, 0xB6, 0xA3, 0xC4, 0xA3, 0xEE,
    0xB2, 0xB0, 0xAE, 0x97, 0x69, 0xEB, 0xFE, 0x71, 0xFC, 0x02, 0xAB, 0x77,
    0xBA, 0xC8, 0xE6, 0x74, 0xE6, 0x7C, 0x63, 0x0E, 0xAF, 0x4C, 0xF7, 0xE7,
    0x11, 0x4A, 0x80, 0x24, 0x72, 0x05, 0x7A, 0x63, 0xD0, 0xF8, 0x91, 0x02,
    0xA6, 0xE7, 0x7D, 0x77, 0xC5, 0xA7, 0x9B, 0x08, 0x11, 0x2E, 0xA0, 0x64,
    0x45, 0x60, 0x46, 0xBC, 0x36, 0xE1, 0x17, 0x71, 0xBE, 0x66, 0x49, 0x2F,
    0xAE, 0x20, 0xA4, 0x76, 0x9C, 0x27, 0x51, 0xCF, 0x4B, 0x34, 0x7A, 0x35,
    0xBC, 0xA4, 0xAA, 0x1C, 0x47, 0x4B, 0xF4, 0x97, 0x22, 0x4E, 0x13, 0x24,
    0xD3, 0xC1, 0x57, 0xDF, 0x4D, 0x84, 0xB9, 0x18, 0x97, 0x99, 0xAC, 0x00,
    0xB3, 0x3D, 0x03, 0x25, 0x60, 0xC8, 0x7A, 0x59, 0xFE, 0x48, 0xFF, 0x28,
    0x3D, 0x10, 0xBB, 0x9E, 0x09, 0x06, 0x2A, 0x61, 0x20, 0x2C, 0xF8, 0x72,
    0xEB, 0x87, 0xE6, 0xD1, 0xFB, 0xB3, 0x66, 0xFC, 0x4A, 0x02, 0xAE, 0xD4,
    0xD8, 0x37, 0xCF, 0xA6, 0x32, 0x25, 0x79, 0x36, 0x0E, 0xF4, 0xED, 0x19,
    0xA2, 0x10, 0x27, 0x96, 0x2F, 0x9F, 0xA9, 0x3D, 0xA4, 0x37, 0x30, 0x11,
    0x51, 0x83, 0xBD, 0xF7, 0xC7, 0xE5, 0xCE, 0xAA, 0xEC, 0xDE, 0x48, 0xA0,
    0x84, 0xF7, 0xB0, 0xF6, 0x4B, 0x8E, 0xF0, 0x89, 0xBD, 0x47, 0x7C, 0x90,
    0xDD, 0x88, 0x12, 0x17, 0x40, 0xD2, 0x4E, 0xA6, 0xC6, 0x11, 0x04, 0x1B,
    0x57, 0xA8, 0x68, 0xB4, 0x61, 0xF4, 0x1B, 0xC6, 0x8B, 0xE8, 0xD9, 0x20,
    0xF2, 0x05, 0xE0, 0x70,
};

}  // namespace

TEST_CASE("XeCryptBnQwNeRsaPubCrypt_rejects_small_keys", "[crypt]") {
  // Keys below 512 bits (8 qwords) must be rejected
  const uint8_t modulus[] = {
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07,
  };
  const uint8_t input[] = {
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
  };
  uint8_t output[8] = {};

  REQUIRE(XeCryptBnQwNeRsaPubCrypt(input, output, modulus, 1, 3) == 0);

  const uint8_t modulus2[] = {
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11,
  };
  const uint8_t input2[] = {
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  };
  uint8_t output2[16] = {};

  REQUIRE(XeCryptBnQwNeRsaPubCrypt(input2, output2, modulus2, 2, 65537) == 0);
}

TEST_CASE("XeCryptBnQwNeRsaPubCrypt_2048bit_identity", "[crypt]") {
  // 1^3 mod modulus = 1
  uint8_t input[256] = {};
  input[7] = 0x01;

  uint8_t output[256] = {};
  uint32_t ret = XeCryptBnQwNeRsaPubCrypt(input, output, pirs_modulus, 0x20, 3);

  REQUIRE(ret == 1);
  uint8_t expected[256] = {};
  expected[7] = 0x01;
  REQUIRE(std::memcmp(output, expected, 256) == 0);
}

TEST_CASE("XeCryptBnQwNeRsaPubCrypt_2048bit_small_base", "[crypt]") {
  // 2^3 = 8 < modulus, so result is 8
  uint8_t input[256] = {};
  input[7] = 0x02;

  uint8_t output[256] = {};
  uint32_t ret = XeCryptBnQwNeRsaPubCrypt(input, output, pirs_modulus, 0x20, 3);

  REQUIRE(ret == 1);
  uint8_t expected[256] = {};
  expected[7] = 0x08;
  REQUIRE(std::memcmp(output, expected, 256) == 0);
}

TEST_CASE("XeCryptBnQwNeRsaPubCrypt_2048bit_large_base", "[crypt]") {
  // Large base that exercises modular reduction
  uint8_t input[256];
  for (int i = 0; i < 256; i++) {
    input[i] = static_cast<uint8_t>(i + 1);
  }
  // Ensure top limb is smaller than modulus top limb (0x8BE8...)
  input[248] = 0x01;
  input[249] = 0x02;
  input[250] = 0x03;
  input[251] = 0x04;
  input[252] = 0x05;
  input[253] = 0x06;
  input[254] = 0x07;
  input[255] = 0x08;

  uint8_t output[256] = {};
  uint32_t ret = XeCryptBnQwNeRsaPubCrypt(input, output, pirs_modulus, 0x20, 3);
  REQUIRE(ret == 1);

  // Deterministic: same input produces same output
  uint8_t output2[256] = {};
  uint32_t ret2 =
      XeCryptBnQwNeRsaPubCrypt(input, output2, pirs_modulus, 0x20, 3);
  REQUIRE(ret2 == 1);
  REQUIRE(std::memcmp(output, output2, 256) == 0);

  // Non-trivial result
  bool all_zero = true;
  for (int i = 0; i < 256; i++) {
    if (output[i] != 0) {
      all_zero = false;
      break;
    }
  }
  REQUIRE_FALSE(all_zero);
}

TEST_CASE("XeCryptBnQwNeRsaPubCrypt_2048bit_known_answer", "[crypt]") {
  // The large base input cubed mod the Pirs modulus, worked out independently.
  uint8_t input[256];
  for (int i = 0; i < 256; i++) {
    input[i] = static_cast<uint8_t>(i + 1);
  }
  for (int i = 0; i < 8; i++) {
    input[248 + i] = static_cast<uint8_t>(i + 1);
  }
  static const uint8_t expected[256] = {
      0x02, 0x3C, 0x10, 0x6F, 0x6B, 0x32, 0xA7, 0xCD, 0xF4, 0x99, 0x65, 0x69,
      0xB1, 0x88, 0x91, 0x55, 0xFB, 0xA9, 0xD9, 0x37, 0x34, 0xBA, 0xE9, 0x7C,
      0x82, 0x29, 0x7B, 0x70, 0xA2, 0x42, 0x28, 0xEB, 0x66, 0x1F, 0x90, 0xC4,
      0x52, 0x07, 0x01, 0x7F, 0x86, 0xF4, 0x85, 0xE8, 0x24, 0xB2, 0xA0, 0xAA,
      0xE2, 0x73, 0xA9, 0xA8, 0xE5, 0x7D, 0x25, 0x6D, 0x87, 0x0E, 0xE0, 0x43,
      0x50, 0xA1, 0xEB, 0x54, 0xF4, 0xCB, 0xD4, 0x53, 0xFD, 0xEE, 0x94, 0xB5,
      0x10, 0x67, 0xE6, 0x18, 0x50, 0x75, 0x7C, 0x0D, 0xE5, 0x01, 0xAB, 0x49,
      0x88, 0xCD, 0x69, 0x23, 0x58, 0xE2, 0x92, 0xE6, 0x35, 0x76, 0x24, 0xA6,
      0x9B, 0x70, 0x32, 0x02, 0x56, 0x6B, 0xBE, 0x5C, 0x21, 0xF4, 0xBA, 0x65,
      0xA1, 0xB6, 0xA7, 0xFC, 0x0A, 0x96, 0x27, 0xA7, 0x5A, 0x1A, 0xAD, 0x35,
      0xF0, 0xA0, 0xF4, 0x27, 0xA2, 0xD4, 0xE1, 0x3C, 0xCD, 0xA6, 0x6C, 0x68,
      0x05, 0xB2, 0x18, 0x28, 0xEF, 0xC4, 0x95, 0xBF, 0x8E, 0xD0, 0xEE, 0x85,
      0x72, 0x5F, 0x15, 0xB6, 0x36, 0xE5, 0xA1, 0x91, 0x9F, 0x90, 0x57, 0xE8,
      0x0E, 0xC2, 0x0E, 0xCF, 0xAA, 0x75, 0x23, 0x4E, 0x83, 0x2E, 0x6B, 0xF6,
      0x56, 0x8B, 0x65, 0x54, 0x21, 0xE7, 0xBE, 0x60, 0xB8, 0xAB, 0xEE, 0xAE,
      0xC4, 0xDF, 0x04, 0xB5, 0x0D, 0x15, 0x64, 0x26, 0x73, 0x43, 0x56, 0xD4,
      0xB9, 0xF9, 0x6B, 0xD3, 0xE8, 0x4B, 0xE0, 0xB2, 0x92, 0x9F, 0x98, 0x51,
      0xA3, 0xC9, 0x58, 0x06, 0x43, 0xD8, 0xDA, 0xA9, 0x77, 0x49, 0x2C, 0xAD,
      0x29, 0x15, 0x5A, 0x61, 0x7A, 0x64, 0x0A, 0xAF, 0xFA, 0x2F, 0x4A, 0x48,
      0xB1, 0xB2, 0xFF, 0xE2, 0xB2, 0x8F, 0xE7, 0x9B, 0x48, 0x41, 0x81, 0x7C,
      0x58, 0x1E, 0xD5, 0x5D, 0x75, 0x70, 0xB6, 0xE7, 0x20, 0x53, 0x99, 0x5E,
      0x65, 0xC5, 0x35, 0x09,
  };

  uint8_t output[256] = {};
  REQUIRE(XeCryptBnQwNeRsaPubCrypt(input, output, pirs_modulus, 0x20, 3) == 1);
  REQUIRE(std::memcmp(output, expected, 256) == 0);
}

TEST_CASE("XeCryptBnQwNeRsaPubCrypt_2048bit_zero_base", "[crypt]") {
  // 0^e mod m = 0
  uint8_t input[256] = {};
  uint8_t output[256];
  std::memset(output, 0xFF, 256);

  uint32_t ret =
      XeCryptBnQwNeRsaPubCrypt(input, output, pirs_modulus, 0x20, 65537);

  REQUIRE(ret == 1);
  for (int i = 0; i < 256; i++) {
    REQUIRE(output[i] == 0x00);
  }
}

namespace {

// A key made for the test only (two primes of 256 bits found with a script,
// not belonging to any real key), in the Xbox limb layout, with the CRT values
// the private operation reads.
void MpiToXboxLimbs(const mbedtls_mpi& m, uint8_t* out, uint32_t qwords) {
  std::vector<uint8_t> be(qwords * 8);
  REQUIRE(mbedtls_mpi_write_binary(&m, be.data(), be.size()) == 0);
  for (uint32_t i = 0; i < qwords; i++) {
    std::memcpy(&out[i * 8], &be[(qwords - 1 - i) * 8], 8);
  }
}

}  // namespace

TEST_CASE("XeCryptBnQwNeRsaPrvCrypt_undoes_the_public_operation", "[crypt]") {
  const uint32_t half = 4;  // 256-bit primes, a 512-bit modulus
  mbedtls_mpi p, q, n, e, phi, d, dp, dq, u, t1, t2;
  for (auto* m : {&p, &q, &n, &e, &phi, &d, &dp, &dq, &u, &t1, &t2}) {
    mbedtls_mpi_init(m);
  }
  REQUIRE(mbedtls_mpi_lset(&e, 65537) == 0);
  REQUIRE(mbedtls_mpi_read_string(
              &p, 16,
              "e0635153967865c0b6b35473215325a6dbc7767bd75b2a8aadd6597efe33413f") ==
          0);
  REQUIRE(mbedtls_mpi_read_string(
              &q, 16,
              "feccfafe325e4aa6beb593ec5f6bce0eed86fc6455a2cc9d2adf7c395c429141") ==
          0);
  REQUIRE(mbedtls_mpi_mul_mpi(&n, &p, &q) == 0);
  REQUIRE(mbedtls_mpi_sub_int(&t1, &p, 1) == 0);
  REQUIRE(mbedtls_mpi_sub_int(&t2, &q, 1) == 0);
  REQUIRE(mbedtls_mpi_mul_mpi(&phi, &t1, &t2) == 0);
  REQUIRE(mbedtls_mpi_inv_mod(&d, &e, &phi) == 0);
  REQUIRE(mbedtls_mpi_mod_mpi(&dp, &d, &t1) == 0);
  REQUIRE(mbedtls_mpi_mod_mpi(&dq, &d, &t2) == 0);
  REQUIRE(mbedtls_mpi_inv_mod(&u, &q, &p) == 0);

  std::vector<uint8_t> key(0x10 + 8 * half * 2 + 5 * half * 8);
  key[3] = half * 2;      // size in qwords, big-endian
  key[7] = 0x01;          // exponent 65537 = 0x10001
  key[6] = 0x01;
  key[5] = 0x00;
  MpiToXboxLimbs(n, &key[0x10], half * 2);
  uint8_t* cursor = &key[0x10 + half * 2 * 8];
  for (auto* m : {&p, &q, &dp, &dq, &u}) {
    MpiToXboxLimbs(*m, cursor, half);
    cursor += half * 8;
  }

  // A message below the modulus, encrypted with the public operation.
  std::vector<uint8_t> message(half * 2 * 8);
  for (size_t i = 0; i < message.size(); ++i) {
    message[i] = static_cast<uint8_t>(i * 7 + 3);
  }
  message[(half * 2 - 1) * 8] = 0x00;  // the top limb, big-endian: well below n
  message[(half * 2 - 1) * 8 + 1] = 0x01;
  std::vector<uint8_t> encrypted(message.size()), decrypted(message.size());
  REQUIRE(XeCryptBnQwNeRsaPubCrypt(message.data(), encrypted.data(),
                                   &key[0x10], half * 2, 65537) == 1);
  REQUIRE(encrypted != message);
  REQUIRE(XeCryptBnQwNeRsaPrvCrypt(encrypted.data(), decrypted.data(),
                                   key.data(), half * 2) == 1);
  REQUIRE(decrypted == message);

  for (auto* m : {&p, &q, &n, &e, &phi, &d, &dp, &dq, &u, &t1, &t2}) {
    mbedtls_mpi_free(m);
  }
}

TEST_CASE("XeCryptBnQwNeRsaPrvCrypt_rejects_more_than_32_qwords_per_prime",
          "[crypt]") {
  std::vector<uint8_t> key(0x10 + 8 * 66 + 5 * 33 * 8, 0);
  std::vector<uint8_t> in(66 * 8, 0), out(66 * 8, 0);
  REQUIRE(XeCryptBnQwNeRsaPrvCrypt(in.data(), out.data(), key.data(), 66) == 0);
  REQUIRE(XeCryptBnQwNeRsaPrvCrypt(in.data(), out.data(), key.data(), 1) == 0);
}

namespace {

int TestRandom(void* context, unsigned char* out, size_t len) {
  auto* state = static_cast<uint64_t*>(context);
  for (size_t i = 0; i < len; ++i) {
    *state = *state * 6364136223846793005ull + 1442695040888963407ull;
    out[i] = static_cast<unsigned char>(*state >> 56);
  }
  return 0;
}

TEST_CASE("XeCryptBnQwNeRsaKeyGen: rejeita tamanhos inválidos", "[rsa]") {
  std::vector<uint8_t> pub(16 + 64 * 8), prv(16 + 64 * 8 + 5 * 32 * 8);
  uint64_t seed = 1;
  for (uint32_t bits : {0u, 384u, 511u, 1000u, 4224u}) {
    REQUIRE(XeCryptBnQwNeRsaKeyGen(bits, 65537, pub.data(), prv.data(),
                                   TestRandom, &seed) == 0);
  }
}

TEST_CASE("XeCryptBnQwNeRsaKeyGen: par de 1024 bits funciona com Pub/Prv",
          "[rsa]") {
  const uint32_t bits = 1024, cqw = bits / 64;
  std::vector<uint8_t> pub(16 + cqw * 8), prv(16 + cqw * 8 + 5 * (cqw / 2) * 8);
  uint64_t seed = 0x1234;
  REQUIRE(XeCryptBnQwNeRsaKeyGen(bits, 65537, pub.data(), prv.data(),
                                 TestRandom, &seed) == 1);
  // Cabeçalho big-endian: cqw = 16, expoente, 0.
  REQUIRE(pub[3] == 16);
  REQUIRE(pub[0] == 0);
  REQUIRE(((pub[4] << 24) | (pub[5] << 16) | (pub[6] << 8) | pub[7]) == 65537);
  REQUIRE(std::memcmp(pub.data(), prv.data(), 16 + cqw * 8) == 0);
  // Mensagem menor que n (qword mais alto, que é o último, zerado).
  std::vector<uint8_t> msg(cqw * 8), enc(cqw * 8), dec(cqw * 8);
  for (uint32_t i = 0; i < (cqw - 1) * 8; ++i) msg[i] = uint8_t(i * 7 + 3);
  REQUIRE(XeCryptBnQwNeRsaPubCrypt(msg.data(), enc.data(), pub.data() + 16,
                                   cqw, 65537) == 1);
  REQUIRE(enc != msg);
  REQUIRE(XeCryptBnQwNeRsaPrvCrypt(enc.data(), dec.data(), prv.data(), cqw) ==
          1);
  REQUIRE(dec == msg);
}

TEST_CASE("XeCryptBnQwNeRsaKeyGen: expoente sem inverso falha", "[rsa]") {
  std::vector<uint8_t> pub(16 + 8 * 8), prv(16 + 8 * 8 + 5 * 4 * 8);
  uint64_t seed = 7;
  // e = 4 é par: nunca tem inverso módulo (P-1)(Q-1).
  REQUIRE(XeCryptBnQwNeRsaKeyGen(512, 4, pub.data(), prv.data(), TestRandom,
                                 &seed) == 0);
}

}  // namespace
