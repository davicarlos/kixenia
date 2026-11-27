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
#include "xenia/kernel/xam/xam_private.h"
#include "xenia/xbox.h"

namespace xe {
namespace kernel {
namespace xam {

// XamXlfs*: the Xbox Live file storage upload queue, which sends files a title
// saved (such as game saves) to the Live service in the background. There is
// no Live service here, so there is never anything to upload.
//
// The meaning of the arguments is read from the call sites in Dance Central 3
// (title 373307D9) and Kinect Sports Season Two, not from documentation:
// XamXlfsInitializeUploadQueue is called with a pointer to a small structure
// whose first dword is 8 (its size) and a pointer to the output the title reads
// back afterwards, and the title compares the result with 0. These stubs return
// success without writing anything, which is what the calls did before they
// existed (an undefined export returns 0), so titles behave as they did.
//
// Each logs the first call only, to say which of them a title uses.
static void LogFirstXlfsCall(std::atomic<bool>& logged, const char* name,
                             uint32_t arg0, uint32_t arg1) {
  if (!logged.exchange(true)) {
    XELOGW(
        "{}: stub, no upload queue (r3={:08X}, r4={:08X}); returns success and "
        "later calls aren't logged",
        name, arg0, arg1);
  }
}

dword_result_t XamXlfsInitializeUploadQueue_entry(dword_t arg0, dword_t arg1) {
  static std::atomic<bool> logged = false;
  LogFirstXlfsCall(logged, "XamXlfsInitializeUploadQueue", arg0, arg1);
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamXlfsInitializeUploadQueue, kNone, kStub);

dword_result_t XamXlfsUninitializeUploadQueue_entry(dword_t arg0,
                                                    dword_t arg1) {
  static std::atomic<bool> logged = false;
  LogFirstXlfsCall(logged, "XamXlfsUninitializeUploadQueue", arg0, arg1);
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamXlfsUninitializeUploadQueue, kNone, kStub);

// xam 17559 (0x816F53E8) mounts the xlfsNNNN: drive only for the queue it
// created, with a signed-in Live user; without Live there is no queue to
// mount, so it fails with E_ACCESSDENIED rather than report a drive that
// does not exist.
dword_result_t XamXlfsMountUploadQueueInstance_entry(dword_t arg0,
                                                     dword_t arg1) {
  static std::atomic<bool> logged = false;
  LogFirstXlfsCall(logged, "XamXlfsMountUploadQueueInstance", arg0, arg1);
  return 0x80070005;  // E_ACCESSDENIED
}
DECLARE_XAM_EXPORT1(XamXlfsMountUploadQueueInstance, kNone, kStub);

dword_result_t XamXlfsUnmountUploadQueueInstance_entry(dword_t arg0,
                                                       dword_t arg1) {
  static std::atomic<bool> logged = false;
  LogFirstXlfsCall(logged, "XamXlfsUnmountUploadQueueInstance", arg0, arg1);
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamXlfsUnmountUploadQueueInstance, kNone, kStub);

}  // namespace xam
}  // namespace kernel
}  // namespace xe

DECLARE_XAM_EMPTY_REGISTER_EXPORTS(Xlfs);
