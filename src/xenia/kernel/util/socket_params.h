/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_SOCKET_PARAMS_H_
#define XENIA_KERNEL_UTIL_SOCKET_PARAMS_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// NetDll_socket(af, tipo, protocolo) (xam 17559, 0x81747878..64):
//   - af fora de {0, 2}: 10047 (WSAEAFNOSUPPORT);
//   - tipo fora de {0, 1 stream, 2 datagrama}: 10044 (WSAESOCKTNOSUPPORT);
//   - protocolo fora de {0, 6 TCP, 17 UDP, 254 VDP}: 10043;
//   - tipo 0 vem do protocolo (17 ou 254 -> datagrama, senão stream);
//   - protocolo 0 vem do tipo (datagrama -> 17, senão 6);
//   - (tipo == stream) tem de ser igual a (protocolo == 6), senão 10043.
constexpr uint32_t kSocketStream = 1;
constexpr uint32_t kSocketDatagram = 2;
constexpr uint32_t kProtoTcp = 6;
constexpr uint32_t kProtoUdp = 17;
constexpr uint32_t kProtoVdp = 254;

struct SocketParams {
  uint32_t error;  // 0 = válido
  uint32_t af;
  uint32_t type;
  uint32_t protocol;
};

inline SocketParams NormalizeSocketParams(uint32_t af, uint32_t type,
                                          uint32_t protocol) {
  if (af != 0 && af != 2) {
    return {10047, af, type, protocol};
  }
  if (type > kSocketDatagram) {
    return {10044, af, type, protocol};
  }
  if (protocol != 0 && protocol != kProtoTcp && protocol != kProtoUdp &&
      protocol != kProtoVdp) {
    return {10043, af, type, protocol};
  }
  if (type == 0) {
    type = (protocol == kProtoUdp || protocol == kProtoVdp) ? kSocketDatagram
                                                            : kSocketStream;
  }
  if (protocol == 0) {
    protocol = type == kSocketDatagram ? kProtoUdp : kProtoTcp;
  }
  if ((type == kSocketStream) != (protocol == kProtoTcp)) {
    return {10043, af, type, protocol};
  }
  return {0, 2, type, protocol};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_SOCKET_PARAMS_H_
