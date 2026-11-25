/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_RMC_REQUEST_H_
#define XENIA_KERNEL_UTIL_RMC_REQUEST_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// RmcDeviceRequest(req) (xboxkrnl 0x2E1): ausente no 1888, conferido no kernel
// 17559 (0x80101328). Porta @2 >= 4 devolve STATUS_INVALID_PARAMETER antes de
// ler o tipo (0x80101338..0x8010134C); tipo 0 grava em +4 o estado do
// dispositivo (0 se ausente) e devolve sucesso; sem dispositivo, os demais
// tipos devolvem STATUS_DEVICE_NOT_CONNECTED na hora. A forma do lado do jogo
// vem da biblioteca de microfone do Dance Central 3. Requisição: u16 tipo @0,
// u16 porta @2, u32 @4 (tipo 0: estado escrito pelo kernel; assíncronos:
// contexto do dono), u32 rotina de conclusão @8 (r3 = req, r4 = NTSTATUS).
//
// Tipo 0 é síncrono: o jogo grava só +0/+2 e lê +4 (0x82CCBA70..BA84) sem
// inicializá-lo; estado 0 leva os chamadores a 0x48F (dispositivo não
// conectado). Os demais tipos: status negativo é resultado final, sem espera
// pela rotina (0x82CCC1C8, 0x82CCCAB8); PENDING sem conclusão trava a espera
// sem timeout em 0x82CCBB84. Sem dispositivo, o emulador recusa na hora.
constexpr uint32_t kRmcStatusSuccess = 0x00000000;
constexpr uint32_t kRmcStatusInvalidParameter = 0xC000000D;
constexpr uint32_t kRmcStatusDeviceNotConnected = 0xC000009D;
constexpr uint16_t kRmcRequestGetStatus = 0;
constexpr uint16_t kRmcPortCount = 4;
constexpr uint32_t kRmcStateNotConnected = 0;

struct RmcResult {
  uint32_t status;
  bool write_state;  // grava kRmcStateNotConnected em +4
};

// O kernel não testa ponteiro nulo (falharia na leitura); o emulador recusa.
inline RmcResult HandleRmcRequest(bool has_request, uint16_t port,
                                  uint16_t request_type) {
  if (!has_request || port >= kRmcPortCount) {
    return {kRmcStatusInvalidParameter, false};
  }
  if (request_type == kRmcRequestGetStatus) {
    return {kRmcStatusSuccess, true};
  }
  return {kRmcStatusDeviceNotConnected, false};
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_RMC_REQUEST_H_
