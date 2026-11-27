/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_private.h"
#include "xenia/xbox.h"

// The Xbox Live Vision camera (the USB webcam that came before the Kinect).
// No camera is ever connected here: XUsbcamCreate succeeds, as titles expect
// (Carcassonne gives up its initialization otherwise), the state stays "not
// connected" and everything that needs the camera says so. Seventeen Kinect
// titles on the shelf import these for their photo modes (The Gunstringer,
// Crashed Ice, Darts VS Zombies, ...) and only call them with a camera.

namespace xe {
namespace kernel {
namespace xboxkrnl {

// Kernel 17559, 0x800E8240: the camera object lives in the title's buffer,
// whose address comes back through handle_out; a buffer under 4760 bytes is
// ERROR_OUTOFMEMORY.
dword_result_t XUsbcamCreate_entry(dword_t buffer,
                                   dword_t buffer_size,  // 0x4B000 640x480?
                                   lpdword_t handle_out) {
  if (buffer_size < 4760) {
    return X_RESULT_FROM_WIN32(14);  // ERROR_OUTOFMEMORY
  }
  if (handle_out) {
    *handle_out = buffer.value();
  }
  // This function should return success.
  // It looks like it only allocates space for usbcam support.
  // returning error code might cause games to initialize incorrectly.
  // "Carcassonne" initalization function checks for result from this
  // function. If value is different than 0 instead of loading
  // rest of the game it returns from initalization function and tries
  // to run game normally which causes crash, due to uninitialized data.
  return X_STATUS_SUCCESS;
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamCreate, kNone, kStub);

dword_result_t XUsbcamDestroy_entry() { return X_ERROR_SUCCESS; }
DECLARE_XBOXKRNL_EXPORT1(XUsbcamDestroy, kNone, kImplemented);

enum class XUsbCamState : uint32_t {
  CamNotConnected = 0x00000000,
  CamInitilizied = 0x00000001,
  CamConnected = 0x00000002,
};

dword_result_t XUsbcamGetState_entry() {
  return static_cast<uint32_t>(XUsbCamState::CamNotConnected);
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamGetState, kNone, kImplemented);

dword_result_t XUsbcamReset_entry() { return X_ERROR_SUCCESS; }
DECLARE_XBOXKRNL_EXPORT1(XUsbcamReset, kNone, kImplemented);

// The capture configuration (resolution, format, frame rate) and the view
// (crop and zoom): nothing to configure without a camera.
dword_result_t XUsbcamSetConfig_entry(lpvoid_t config) {
  return X_ERROR_DEVICE_NOT_CONNECTED;
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamSetConfig, kNone, kImplemented);

dword_result_t XUsbcamGetConfig_entry(lpvoid_t config) {
  return X_ERROR_DEVICE_NOT_CONNECTED;
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamGetConfig, kNone, kImplemented);

dword_result_t XUsbcamSetView_entry(lpvoid_t view) {
  return X_ERROR_DEVICE_NOT_CONNECTED;
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamSetView, kNone, kImplemented);

dword_result_t XUsbcamGetView_entry(lpvoid_t view) {
  return X_ERROR_DEVICE_NOT_CONNECTED;
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamGetView, kNone, kImplemented);

dword_result_t XUsbcamSetCaptureMode_entry(dword_t mode) {
  return X_ERROR_DEVICE_NOT_CONNECTED;
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamSetCaptureMode, kNone, kImplemented);

// Kernel 17559, 0x800E8690: (camera, buffer, size, callback, context). The
// callback and context go into the camera's request; there is no XOVERLAPPED.
// Without a camera it is 1167 and nothing is written.
dword_result_t XUsbcamReadFrame_entry(dword_t camera, lpvoid_t buffer,
                                      dword_t buffer_size, dword_t callback,
                                      dword_t context) {
  return X_ERROR_DEVICE_NOT_CONNECTED;
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamReadFrame, kNone, kImplemented);

// Kernel 17559, 0x800E8780: r3 is the camera and r4/r5 pick the picture's
// format; the callback and its context come on the stack. Without a camera it
// is 1167 and nothing is written.
dword_result_t XUsbcamSnapshot_entry(dword_t camera, dword_t format,
                                     dword_t format2) {
  return X_ERROR_DEVICE_NOT_CONNECTED;
}
DECLARE_XBOXKRNL_EXPORT1(XUsbcamSnapshot, kNone, kImplemented);

}  // namespace xboxkrnl
}  // namespace kernel
}  // namespace xe

DECLARE_XBOXKRNL_EMPTY_REGISTER_EXPORTS(Usbcam);
