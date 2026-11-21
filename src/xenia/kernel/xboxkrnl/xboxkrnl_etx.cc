/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <atomic>

#include "xenia/base/logging.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_private.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {
namespace xboxkrnl {

// EtxProducer*: an event tracing producer (Etx, with the Xwpp variants, is the
// kernel's tracing interface). Titles register a producer, log events to it
// and unregister it; with no trace consumer attached, nothing is recorded.
//
// What is known comes from the call sites in Dance Central 3 (373307D9), not
// from documentation: EtxProducerRegister is called with six arguments, the
// last of which is a pointer to memory in the title's own object, with 64
// passed just before it (r7), and EtxProducerUnregister is later called with
// that same pointer. These stubs return success without writing anything,
// which is what the calls did before they existed (an undefined export
// returns 0), so titles behave as they did. Each logs its first call only.
static void LogFirstEtxCall(std::atomic<bool>& logged, const char* name,
                            uint32_t arg0, uint32_t arg1) {
  if (!logged.exchange(true)) {
    XELOGW(
        "{}: stub, tracing is not recorded (r3={:08X}, r4={:08X}); returns "
        "success and later calls aren't logged",
        name, arg0, arg1);
  }
}

dword_result_t EtxProducerRegister_entry(dword_t arg0, dword_t arg1,
                                         dword_t arg2, dword_t arg3,
                                         dword_t arg4, dword_t arg5) {
  static std::atomic<bool> logged = false;
  LogFirstEtxCall(logged, "EtxProducerRegister", arg0, arg1);
  return X_STATUS_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(EtxProducerRegister, kDebug, kStub);

dword_result_t EtxProducerUnregister_entry(dword_t arg0) {
  static std::atomic<bool> logged = false;
  LogFirstEtxCall(logged, "EtxProducerUnregister", arg0, 0);
  return X_STATUS_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(EtxProducerUnregister, kDebug, kStub);

dword_result_t EtxProducerLog_entry(dword_t arg0, dword_t arg1) {
  static std::atomic<bool> logged = false;
  LogFirstEtxCall(logged, "EtxProducerLog", arg0, arg1);
  return X_STATUS_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(EtxProducerLog, kDebug, kStub);

}  // namespace xboxkrnl
}  // namespace kernel
}  // namespace xe

DECLARE_XBOXKRNL_EMPTY_REGISTER_EXPORTS(Etx);
