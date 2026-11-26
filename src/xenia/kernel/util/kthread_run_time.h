/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_KTHREAD_RUN_TIME_H_
#define XENIA_KERNEL_UTIL_KTHREAD_RUN_TIME_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// KTHREAD+0x58 é o tempo de execução da thread em ticks de 1 ms: a cada tick a
// interrupção de relógio do kernel 17559 (0x800771A0 na CPU 0, 0x80077318 nas
// outras) soma 1 na thread que está rodando naquela CPU
// (lwz 256(r13) em 0x80077218; +0x58 += 1 em 0x8007727C..84). Só anda
// enquanto a thread roda. Jogos usam o campo como relógio de tempo limite
// (ex.: Ski Race, espera em 0x823CA1B8 que desiste após 5000).
// Aqui o tick do host pode atrasar ou juntar disparos, então soma-se a
// diferença em ms desde o último tick (a subtração sem sinal trata a volta).
inline uint32_t ChargeRunTimeTicks(uint32_t run_time, uint32_t last_tick_ms,
                                   uint32_t now_tick_ms) {
  return run_time + (now_tick_ms - last_tick_ms);
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_KTHREAD_RUN_TIME_H_
