/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XEX_PRIVILEGE_H_
#define XENIA_KERNEL_UTIL_XEX_PRIVILEGE_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// XexCheckExecutablePrivilege (kernel 17559, 0x80079688): lê o campo de
// cabeçalho XEX ((priv & ~0x1F) + 0x6000) << 3 e testa o bit (priv & 31).
// Privilégios 0..31 vêm de SYSTEM_FLAGS (0x30000), 32..63 de SYSTEM_FLAGS_32
// (0x30100), 64..95 de SYSTEM_FLAGS_64 (0x30200).
inline uint32_t PrivilegeHeaderKey(uint32_t privilege) {
  return ((privilege & ~0x1Fu) + 0x6000u) << 3;
}

inline uint32_t PrivilegeMask(uint32_t privilege) {
  return 1u << (privilege & 31);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XEX_PRIVILEGE_H_
