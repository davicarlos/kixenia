/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include <mutex>
#include <set>
#include <utility>

#include "xenia/base/logging.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/overlapped_result.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xam/xam_private.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_error.h"
#include "xenia/kernel/xevent.h"
#include "xenia/kernel/xthread.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {
namespace xam {

// Logs a message to an app the emulator doesn't have, once for each app and
// message pair. The message number and its buffer are what is needed to work
// out what a title is asking for, and a title that retries would otherwise
// print the same line every time.
static void LogUndefinedAppMessage(const char* caller, uint32_t app,
                                   uint32_t message, uint32_t buffer_ptr,
                                   uint32_t buffer_length) {
  static std::mutex logged_mutex;
  static std::set<std::pair<uint32_t, uint32_t>> logged;
  {
    std::lock_guard<std::mutex> lock(logged_mutex);
    if (!logged.emplace(app, message).second) {
      return;
    }
  }
  XELOGE(
      "{}: app {:08X} undefined (message {:08X}, buffer {:08X}, length {}; "
      "further messages like this aren't logged)",
      caller, app, message, buffer_ptr, buffer_length);
}

dword_result_t XMsgInProcessCall_entry(dword_t app, dword_t message,
                                       dword_t arg1, dword_t arg2) {
  auto result = kernel_state()->app_manager()->DispatchMessageSync(app, message,
                                                                   arg1, arg2);
  if (result == X_ERROR_NOT_FOUND) {
    LogUndefinedAppMessage("XMsgInProcessCall", app, message, arg1, arg2);
  }
  return result;
}
DECLARE_XAM_EXPORT1(XMsgInProcessCall, kNone, kImplemented);

dword_result_t XMsgSystemProcessCall_entry(dword_t app, dword_t message,
                                           dword_t buffer,
                                           dword_t buffer_length) {
  auto result = kernel_state()->app_manager()->DispatchMessageAsync(
      app, message, buffer, buffer_length);
  if (result == X_ERROR_NOT_FOUND) {
    LogUndefinedAppMessage("XMsgSystemProcessCall", app, message, buffer,
                           buffer_length);
  }
  return result;
}
DECLARE_XAM_EXPORT1(XMsgSystemProcessCall, kNone, kImplemented);

X_HRESULT xeXMsgStartIORequestEx(uint32_t app, uint32_t message,
                                 uint32_t overlapped_ptr, uint32_t buffer_ptr,
                                 uint32_t buffer_length,
                                 X_TASK_ARGS* xam_task_args_ptr) {
  auto result = kernel_state()->app_manager()->DispatchMessageAsync(
      app, message, buffer_ptr, buffer_length, overlapped_ptr);
  if (result == X_E_NOTFOUND) {
    LogUndefinedAppMessage("XMsgStartIORequestEx", app, message, buffer_ptr,
                           buffer_length);
    result = X_E_INVALIDARG;
    XThread::SetLastError(X_ERROR_NOT_FOUND);
    if (overlapped_ptr) {
      kernel_state()->CompleteOverlappedImmediate(overlapped_ptr, result);
      result = X_ERROR_IO_PENDING;
    }
  }
  if (result == X_ERROR_SUCCESS || result == X_ERROR_IO_PENDING) {
    XThread::SetLastError(0);
  }
  return result;
}

dword_result_t XMsgStartIORequestEx_entry(
    dword_t app, dword_t message, pointer_t<XAM_OVERLAPPED> overlapped_ptr,
    dword_t buffer_ptr, dword_t buffer_length,
    pointer_t<X_TASK_ARGS> xam_task_args_ptr) {
  return xeXMsgStartIORequestEx(app, message, overlapped_ptr, buffer_ptr,
                                buffer_length, xam_task_args_ptr);
}
DECLARE_XAM_EXPORT1(XMsgStartIORequestEx, kNone, kImplemented);

dword_result_t XMsgStartIORequest_entry(
    dword_t app, dword_t message, pointer_t<XAM_OVERLAPPED> overlapped_ptr,
    dword_t buffer_ptr, dword_t buffer_length) {
  return xeXMsgStartIORequestEx(app, message, overlapped_ptr, buffer_ptr,
                                buffer_length, nullptr);
}
DECLARE_XAM_EXPORT1(XMsgStartIORequest, kNone, kImplemented);

dword_result_t XMsgCancelIORequest_entry(
    pointer_t<XAM_OVERLAPPED> overlapped_ptr, dword_t wait) {
  X_HANDLE event_handle = XOverlappedGetEvent(overlapped_ptr);
  if (event_handle && wait) {
    auto ev =
        kernel_state()->object_table()->LookupObject<XEvent>(event_handle);
    if (ev) {
      ev->Wait(0, 0, true, nullptr);
    }
  }

  return 0;
}
DECLARE_XAM_EXPORT1(XMsgCancelIORequest, kNone, kImplemented);

dword_result_t XMsgCompleteIORequest_entry(
    pointer_t<XAM_OVERLAPPED> overlapped_ptr, dword_t result,
    dword_t extended_error, dword_t length) {
  kernel_state()->CompleteOverlappedImmediateEx(overlapped_ptr, result,
                                                extended_error, length);
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT2(XMsgCompleteIORequest, kNone, kImplemented, kSketchy);

// xam 17559, 0x816A2898; ver util/overlapped_result.h. Depois da espera
// devolve o resultado da operação relido do overlapped, não o da espera.
dword_result_t XamGetOverlappedResult_entry(
    pointer_t<XAM_OVERLAPPED> overlapped_ptr, lpdword_t length_ptr,
    dword_t wait) {
  switch (util::OverlappedResultStep(overlapped_ptr->result, wait != 0,
                                     overlapped_ptr->event)) {
    case util::OverlappedStep::kIncomplete:
      return util::kOverlappedIncomplete;
    case util::OverlappedStep::kWait: {
      auto ev = kernel_state()->object_table()->LookupObject<XEvent>(
          overlapped_ptr->event);
      uint32_t status = ev ? ev->Wait(3, 1, 1, nullptr)
                           : uint32_t(X_STATUS_INVALID_HANDLE);
      if (!util::OverlappedWaitSucceeded(status)) {
        return xboxkrnl::xeRtlNtStatusToDosError(status);
      }
      break;
    }
    case util::OverlappedStep::kFinish:
      break;
  }

  if (length_ptr) {
    *length_ptr = overlapped_ptr->length;
  }
  return static_cast<uint32_t>(overlapped_ptr->result);
}
DECLARE_XAM_EXPORT2(XamGetOverlappedResult, kNone, kImplemented, kSketchy);

}  // namespace xam
}  // namespace kernel
}  // namespace xe

DECLARE_XAM_EMPTY_REGISTER_EXPORTS(Msg);
