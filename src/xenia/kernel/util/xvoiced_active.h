/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_UTIL_XVOICED_ACTIVE_H_
#define XENIA_KERNEL_UTIL_XVOICED_ACTIVE_H_

#include <cstdint>

namespace xe {
namespace kernel {
namespace util {

// XamVoiceIsActiveProcess (xam 17559 0x816FB4D0) só salta para
// XVoicedIsActiveProcess do kernel (17559 0x80101DE8): devolve
// (tipo do processo atual != 1) == G, onde G (byte em 0x80188048, 0 na imagem)
// só é gravado por XVoicedActivate (0x80101DC8), que o xam chama no chat de
// sistema/party. Sem party, um título (tipo 1) recebe 1.
inline bool XVoicedIsActiveProcess(uint32_t process_type,
                                   bool voiced_activated) {
  return (process_type != 1) == voiced_activated;
}

}  // namespace util
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_UTIL_XVOICED_ACTIVE_H_
